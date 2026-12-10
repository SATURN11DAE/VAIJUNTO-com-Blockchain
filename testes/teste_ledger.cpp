// TESTES DE UNIDADE DAS REGRAS DO LEDGER (sem rede, sem threads)
//
// Usam as funções reais de util.cpp, assinatura.cpp (Ed25519 de verdade) e escolhaDeCadeia.hpp.
// Os blocos são montados à mão, então o "relógio" (timestamp do bloco) é controlado pelo teste:
// dá para simular "3 dias antes da viagem", "depois da chegada" etc.
//
// Compilar: make teste-ledger   (ver testes/Makefile.testes)

#include <functional>
#include <iostream>
#include <numeric>
#include <string>
#include <vector>

#include "assinatura.hpp"
#include "escolhaDeCadeia.hpp"
#include "util.hpp"

using namespace std;

// ---------- mini framework ----------
static int falhas = 0, verificacoes = 0;
#define CHECAR(cond, msg)                                                                   \
    do {                                                                                    \
        verificacoes++;                                                                     \
        if (!(cond)) {                                                                      \
            falhas++;                                                                       \
            cout << "    FALHOU: " << msg << "  [" << #cond << "] linha " << __LINE__ << "\n"; \
        }                                                                                   \
    } while (0)

static void secao(const string &nome) { cout << "\n== " << nome << " ==\n"; }
static void caso(const string &nome) { cout << "  - " << nome << "\n"; }

// ---------- contas de teste ----------
struct Conta {
    string nome;
    assinatura::ParDeChaves chaves;
};
static Conta conta(const string &nome) { return {nome, assinatura::parDeChavesDaSemente("teste-" + nome)}; }

static Conta alice = conta("alice"), bob = conta("bob"), carol = conta("carol"), mallory = conta("mallory");
static Conta m1 = conta("motorista1"), m2 = conta("motorista2");

static Transferencia assinada(const Conta &c, const string &tipo, const string &destino, long long valor,
                              const string &detalhe = "") {
    Transferencia tx;
    tx.tipo = tipo;
    tx.origem = c.nome;
    tx.destino = destino;
    tx.valor = valor;
    tx.detalhe = detalhe;
    assinarTransacao(tx, c.chaves.privada);
    return tx;
}
static Transferencia cadastro(const Conta &c) { return assinada(c, "CADASTRO", "", 0, c.chaves.publica); }
static Transferencia pagar(const Conta &de, const Conta &para, long long valor) {
    return assinada(de, "TRANSFERENCIA", para.nome, valor);
}

// ---------- ledger em memória ----------
// Base de tempo fixa: 2030-01-01 00:00 UTC (= 2029-12-31 21:00 em Brasília)
constexpr long long DIA = 1893456000LL;
constexpr long long HORA = 3600;

struct Ledger {
    vector<Bloco> blocos{criarBlocoGenesis()};
    Saldos estado;
    string ultimoErro;

    Ledger() {
        string e;
        cadeiaValida(blocos, estado, e);
    }

    Bloco montar(const vector<Transferencia> &txs, long long ts, const string &proponente = "Eriador") const {
        Bloco b;
        b.indice = blocos.back().indice + 1;
        b.timestamp = ts;
        b.hashAnterior = blocos.back().hash;
        b.proponente = proponente;
        b.txs = txs;
        b.hash = calcularHashDoBloco(b);
        return b;
    }

    // Tenta anexar um bloco; só grava se for válido (como anexarBloco no nó)
    bool anexar(const Bloco &b) {
        Saldos copia = estado;
        if (!blocoValidoApos(blocos.back(), b, copia, ultimoErro)) return false;
        blocos.push_back(b);
        estado = std::move(copia);
        return true;
    }
    bool bloco(const vector<Transferencia> &txs, long long ts) { return anexar(montar(txs, ts)); }

    long long saldo(const Conta &c) const {
        auto it = estado.find(c.nome);
        return it == estado.end() ? 0 : it->second;
    }
};

// Tokens nunca surgem nem somem: saldos + o que está guardado em reservas = bônus de cada cadastro
static bool tokensConservados(const Saldos &s) {
    long long total = 0;
    for (const auto &[c, v] : s) total += v;
    for (const auto &[id, r] : s.reservas) {
        if (r.estado == "ATIVA" || r.estado == "AGUARDANDO_CONFIRMACAO") total += r.valor;
    }
    return total == bonusCadastroTokens * static_cast<long long>(s.chaves.size());
}

static Ledger ledgerComContas(const vector<Conta> &contas, long long ts) {
    Ledger l;
    vector<Transferencia> txs;
    for (const auto &c : contas) txs.push_back(cadastro(c));
    if (!l.bloco(txs, ts)) cout << "    (setup falhou: " << l.ultimoErro << ")\n";
    return l;
}

// =====================================================================
// 1) GASTO DUPLO
// =====================================================================
static void testeGastoDuplo() {
    secao("GASTO DUPLO");
    const long long t = DIA - 10 * 24 * HORA;

    caso("dois pagamentos no MESMO bloco que somam mais que o saldo");
    {
        Ledger l = ledgerComContas({alice, bob, carol}, t);
        CHECAR(l.saldo(alice) == 200, "alice comeca com o bonus de 200");
        bool ok = l.bloco({pagar(alice, bob, 150), pagar(alice, carol, 150)}, t + 1);
        CHECAR(!ok, "bloco com gasto duplo precisa ser rejeitado");
        CHECAR(l.ultimoErro.find("Saldo insuficiente") != string::npos, "erro deve ser saldo insuficiente: " + l.ultimoErro);
        CHECAR(l.saldo(alice) == 200 && l.saldo(bob) == 200 && l.saldo(carol) == 200, "nenhum saldo pode mudar");
        CHECAR(l.blocos.size() == 2, "cadeia nao cresce");
    }

    caso("no proponente, a 2a transacao do lote cai sozinha (a 1a segue)");
    {
        // Mesma lógica de processarLote: cada tx é testada sobre o estado já alterado pelas anteriores
        Ledger l = ledgerComContas({alice, bob, carol}, t);
        Saldos lote = l.estado;
        string e1, e2;
        bool primeira = aplicarTransacoes({pagar(alice, bob, 150)}, 2, t + 1, lote, e1, 0);
        bool segunda = aplicarTransacoes({pagar(alice, carol, 150)}, 2, t + 1, lote, e2, 1);
        CHECAR(primeira, "primeiro pagamento aceito");
        CHECAR(!segunda, "segundo pagamento (mesmos tokens) rejeitado");
        CHECAR(lote.at("alice") == 50 && lote.at("bob") == 350 && lote.at("carol") == 200, "so o primeiro foi aplicado");
    }

    caso("gasto duplo em blocos consecutivos");
    {
        Ledger l = ledgerComContas({alice, bob, carol}, t);
        CHECAR(l.bloco({pagar(alice, bob, 150)}, t + 1), "1o pagamento confirmado");
        CHECAR(!l.bloco({pagar(alice, carol, 150)}, t + 2), "2o pagamento com os mesmos tokens rejeitado");
        CHECAR(l.saldo(alice) == 50 && l.saldo(carol) == 200, "saldos intactos");
    }

    caso("replay: reenviar a MESMA transacao assinada (mesmo nonce)");
    {
        Ledger l = ledgerComContas({alice, bob}, t);
        Transferencia tx = pagar(alice, bob, 50);
        CHECAR(l.bloco({tx}, t + 1), "primeira vez aceita");
        CHECAR(!l.bloco({tx}, t + 2), "replay rejeitado");
        CHECAR(l.ultimoErro.find("Nonce repetido") != string::npos, "erro deve ser nonce repetido: " + l.ultimoErro);
        Ledger l2 = ledgerComContas({alice, bob}, t);
        CHECAR(!l2.bloco({tx, tx}, t + 1), "a mesma tx duas vezes no mesmo bloco tambem e rejeitada");
        CHECAR(l.saldo(alice) == 150 && l.saldo(bob) == 250, "bob recebeu so uma vez");
    }

    caso("aumentar o valor de uma transacao assinada invalida a assinatura");
    {
        Ledger l = ledgerComContas({alice, bob}, t);
        Transferencia tx = pagar(alice, bob, 10);
        tx.valor = 190;
        CHECAR(!l.bloco({tx}, t + 1), "assinatura nao confere com o valor alterado");
        CHECAR(l.ultimoErro.find("Assinatura inv") != string::npos, "erro de assinatura: " + l.ultimoErro);
    }

    caso("mallory tenta gastar os tokens da alice assinando com a propria chave");
    {
        Ledger l = ledgerComContas({alice, bob, mallory}, t);
        Transferencia tx = pagar(mallory, bob, 100);
        tx.origem = "alice";  // finge ser a alice
        CHECAR(!l.bloco({tx}, t + 1), "rejeitado: a assinatura nao e da chave da alice");
    }

    caso("ultima vaga reservada duas vezes (gasto duplo de vaga)");
    {
        Ledger l = ledgerComContas({alice, bob, m1}, t);
        long long saida = DIA + 11 * HORA;  // 08:00 em Brasília
        CHECAR(l.bloco({assinada(m1, "CARONA", "", 0, "Aracaju|Salvador|1|40|800|1100|" + to_string(saida))}, t + 1),
               "carona com 1 vaga criada: " + l.ultimoErro);
        bool ok = l.bloco({assinada(alice, "RESERVA", "C2-0", 0), assinada(bob, "RESERVA", "C2-0", 0)}, t + 2);
        CHECAR(!ok, "duas reservas para 1 vaga no mesmo bloco: rejeitado");
        CHECAR(l.bloco({assinada(alice, "RESERVA", "C2-0", 0)}, t + 3), "alice reserva");
        CHECAR(!l.bloco({assinada(bob, "RESERVA", "C2-0", 0)}, t + 4), "bob nao consegue a mesma vaga");
        CHECAR(l.ultimoErro.find("sem vagas") != string::npos, "erro de vaga: " + l.ultimoErro);
        CHECAR(l.saldo(bob) == 200, "bob nao pagou nada");
    }

    caso("tokens em custodia de uma reserva nao podem ser gastos de novo");
    {
        Ledger l = ledgerComContas({alice, bob, m1}, t);
        long long saida = DIA + 11 * HORA;
        l.bloco({assinada(m1, "CARONA", "", 0, "Aracaju|Salvador|3|150|800|1100|" + to_string(saida))}, t + 1);
        CHECAR(l.bloco({assinada(alice, "RESERVA", "C2-0", 0)}, t + 2), "reserva de 150 aceita");
        CHECAR(!l.bloco({pagar(alice, bob, 100)}, t + 3), "alice so tem 50 livres");
        CHECAR(tokensConservados(l.estado), "conservacao de tokens");
    }

    caso("fork: dois blocos concorrentes no mesmo indice, so um entra");
    {
        Ledger l = ledgerComContas({alice, bob, carol}, t);
        Bloco a = l.montar({pagar(alice, bob, 150)}, t + 1, "Eriador");
        Bloco b = l.montar({pagar(alice, carol, 150)}, t + 1, "Gondor");
        CHECAR(l.anexar(a), "bloco A entra");
        CHECAR(!l.anexar(b), "bloco B (mesmo indice, gasta os mesmos tokens) nao encaixa depois de A");
        CHECAR(l.saldo(carol) == 200, "carol nao recebeu");
    }
}

// =====================================================================
// 2) PAGAMENTO DE ITINERÁRIO
// =====================================================================
// Trecho 1: Aracaju -> Salvador, 08:00-11:00 (Brasília), 40 tokens, 2 vagas  (motorista1)
// Trecho 2: Salvador -> Feira, 12:00-14:00, 30 tokens, 1 vaga                (motorista2)
static const long long saida1 = DIA + 11 * HORA, saida2 = DIA + 15 * HORA;
static const string trecho1 = "Aracaju|Salvador|2|40|800|1100|" + to_string(saida1);
static const string trecho2 = "Salvador|Feira|1|30|1200|1400|" + to_string(saida2);

static Ledger ledgerComTrechos(long long t) {
    Ledger l = ledgerComContas({alice, bob, carol, m1, m2}, t);
    if (!l.bloco({assinada(m1, "CARONA", "", 0, trecho1), assinada(m2, "CARONA", "", 0, trecho2)}, t + 1)) {
        cout << "    (setup das caronas falhou: " << l.ultimoErro << ")\n";
    }
    return l;  // caronas C2-0 e C2-1
}

static void testeItinerario() {
    secao("PAGAMENTO DE ITINERARIO");
    const long long t = DIA - 3 * 24 * HORA;  // 3 dias antes da viagem

    caso("reserva do itinerario debita a soma dos trechos e guarda em custodia");
    {
        Ledger l = ledgerComTrechos(t);
        CHECAR(l.bloco({assinada(alice, "RESERVA_ITINERARIO", "", 0, "C2-0,C2-1")}, t + 2), "itinerario aceito: " + l.ultimoErro);
        CHECAR(l.saldo(alice) == 200 - 70, "alice pagou 40 + 30");
        CHECAR(l.saldo(m1) == 200 && l.saldo(m2) == 200, "motoristas ainda nao recebem (custodia)");
        const Reserva &r0 = l.estado.reservas.at("R3-0-0");
        const Reserva &r1 = l.estado.reservas.at("R3-0-1");
        CHECAR(r0.valor == 40 && r1.valor == 30, "cada trecho guarda o seu preco");
        CHECAR(r0.itinerario == "I3-0" && r1.itinerario == "I3-0", "os dois trechos pertencem ao itinerario I3-0");
        CHECAR(l.estado.caronas.at("C2-0").vagasLivres == 1 && l.estado.caronas.at("C2-1").vagasLivres == 0, "vagas ocupadas");
        CHECAR(tokensConservados(l.estado), "conservacao de tokens");
    }

    caso("tudo ou nada: saldo so cobre o 1o trecho -> nenhum trecho e reservado");
    {
        Ledger l = ledgerComTrechos(t);
        CHECAR(l.bloco({pagar(carol, bob, 150)}, t + 2), "carol fica com 50");
        CHECAR(!l.bloco({assinada(carol, "RESERVA_ITINERARIO", "", 0, "C2-0,C2-1")}, t + 3), "itinerario de 70 rejeitado");
        CHECAR(l.ultimoErro.find("Trecho 2") != string::npos, "falha apontada no trecho 2: " + l.ultimoErro);
        CHECAR(l.saldo(carol) == 50, "carol nao perdeu os 40 do trecho 1");
        CHECAR(l.estado.caronas.at("C2-0").vagasLivres == 2, "vaga do trecho 1 nao ficou presa");
    }

    caso("tudo ou nada: trecho 2 lotado -> trecho 1 tambem nao e cobrado");
    {
        Ledger l = ledgerComTrechos(t);
        CHECAR(l.bloco({assinada(bob, "RESERVA", "C2-1", 0)}, t + 2), "bob pega a unica vaga do trecho 2");
        CHECAR(!l.bloco({assinada(alice, "RESERVA_ITINERARIO", "", 0, "C2-0,C2-1")}, t + 3), "itinerario rejeitado");
        CHECAR(l.saldo(alice) == 200, "alice nao pagou nada");
    }

    caso("trechos fora de ordem (nao se conectam) sao rejeitados");
    {
        Ledger l = ledgerComTrechos(t);
        CHECAR(!l.bloco({assinada(alice, "RESERVA_ITINERARIO", "", 0, "C2-1,C2-0")}, t + 2), "Salvador->Feira e depois Aracaju->Salvador");
        CHECAR(l.ultimoErro.find("conectam") != string::npos, "erro de conexao: " + l.ultimoErro);
    }

    caso("conexao impossivel (2o trecho sai antes do 1o chegar)");
    {
        Ledger l = ledgerComContas({alice, m1, m2}, t);
        string cedo = "Salvador|Feira|1|30|1000|1200|" + to_string(DIA + 13 * HORA);  // sai 10:00, trecho 1 chega 11:00
        l.bloco({assinada(m1, "CARONA", "", 0, trecho1), assinada(m2, "CARONA", "", 0, cedo)}, t + 1);
        CHECAR(!l.bloco({assinada(alice, "RESERVA_ITINERARIO", "", 0, "C2-0,C2-1")}, t + 2), "rejeitado");
        CHECAR(l.ultimoErro.find("imposs") != string::npos, "erro de conexao impossivel: " + l.ultimoErro);
    }

    caso("um trecho nao pode ser cancelado sozinho");
    {
        Ledger l = ledgerComTrechos(t);
        l.bloco({assinada(alice, "RESERVA_ITINERARIO", "", 0, "C2-0,C2-1")}, t + 2);
        CHECAR(!l.bloco({assinada(alice, "CANCELAR_RESERVA", "R3-0-0", 0)}, t + 3), "cancelar trecho avulso rejeitado");
    }

    caso("viagem concluida: cada motorista recebe o seu trecho apos a confirmacao");
    {
        Ledger l = ledgerComTrechos(t);
        l.bloco({assinada(alice, "RESERVA_ITINERARIO", "", 0, "C2-0,C2-1")}, t + 2);
        CHECAR(!l.bloco({assinada(m1, "CONCLUIR_CARONA", "C2-0", 0)}, saida1 + HORA), "nao conclui antes da chegada");
        long long depois = DIA + 18 * HORA;  // 15:00 em Brasília, os dois trechos ja chegaram
        CHECAR(l.bloco({assinada(m1, "CONCLUIR_CARONA", "C2-0", 0), assinada(m2, "CONCLUIR_CARONA", "C2-1", 0)}, depois),
               "motoristas concluem: " + l.ultimoErro);
        CHECAR(l.saldo(m1) == 200 && l.saldo(m2) == 200, "ainda em custodia ate a passageira confirmar");
        CHECAR(!l.bloco({assinada(bob, "CONFIRMAR_VIAGEM", "R3-0-0", 0)}, depois + 1), "outra pessoa nao confirma");
        CHECAR(l.bloco({assinada(alice, "CONFIRMAR_VIAGEM", "R3-0-0", 0)}, depois + 2), "alice confirma trecho 1");
        CHECAR(l.saldo(m1) == 240 && l.saldo(m2) == 200, "motorista1 recebe 40");
        CHECAR(!l.bloco({assinada(alice, "CONFIRMAR_VIAGEM", "R3-0-0", 0)}, depois + 3), "confirmar de novo nao paga duas vezes");
        CHECAR(l.bloco({assinada(alice, "CONFIRMAR_VIAGEM", "R3-0-1", 0)}, depois + 4), "alice confirma trecho 2");
        CHECAR(l.saldo(m2) == 230, "motorista2 recebe 30");
        CHECAR(l.saldo(alice) == 130, "alice pagou exatamente 70");
        CHECAR(l.estado.caronas.at("C2-0").estado == "CONCLUIDA" && l.estado.caronas.at("C2-1").estado == "CONCLUIDA", "caronas concluidas");
        CHECAR(tokensConservados(l.estado), "conservacao de tokens");
    }

    caso("cancelar o itinerario com 3 dias de antecedencia devolve 100%");
    {
        Ledger l = ledgerComTrechos(t);
        l.bloco({assinada(alice, "RESERVA_ITINERARIO", "", 0, "C2-0,C2-1")}, t + 2);
        CHECAR(l.bloco({assinada(alice, "CANCELAR_ITINERARIO", "I3-0", 0)}, t + 3), "cancelado: " + l.ultimoErro);
        CHECAR(l.saldo(alice) == 200, "devolucao integral");
        CHECAR(l.estado.caronas.at("C2-1").vagasLivres == 1, "vaga liberada");
    }

    caso("cancelar o itinerario 10h antes retem 20% de cada trecho para o motorista");
    {
        Ledger l = ledgerComTrechos(t);
        l.bloco({assinada(alice, "RESERVA_ITINERARIO", "", 0, "C2-0,C2-1")}, t + 2);
        CHECAR(l.bloco({assinada(alice, "CANCELAR_ITINERARIO", "I3-0", 0)}, saida1 - 10 * HORA), "cancelado");
        CHECAR(l.saldo(m1) == 208 && l.saldo(m2) == 206, "retencao 20%: 8 e 6 tokens");
        CHECAR(l.saldo(alice) == 200 - 14, "alice recebe 56");
        CHECAR(tokensConservados(l.estado), "conservacao de tokens");
    }

    caso("motorista cancela o trecho 2: o itinerario inteiro e devolvido");
    {
        Ledger l = ledgerComTrechos(t);
        l.bloco({assinada(alice, "RESERVA_ITINERARIO", "", 0, "C2-0,C2-1")}, t + 2);
        CHECAR(l.bloco({assinada(m2, "CANCELAR_CARONA", "C2-1", 0)}, t + 3), "cancelamento do motorista");
        CHECAR(l.saldo(alice) == 200, "alice recebe os 70 de volta (trecho 1 nao serve sem o 2)");
        CHECAR(l.estado.reservas.at("R3-0-0").estado == "CANCELADA", "trecho 1 tambem cancelado");
        CHECAR(l.estado.caronas.at("C2-0").vagasLivres == 2, "vaga do trecho 1 liberada");
    }
}

// =====================================================================
// 3) ADULTERAÇÃO DE HISTÓRICO
// =====================================================================
static Ledger ledgerHonesto() {
    const long long t = DIA - 10 * 24 * HORA;
    Ledger l = ledgerComContas({alice, bob, carol, mallory}, t);
    l.bloco({pagar(alice, bob, 100)}, t + 10);    // bloco 2
    l.bloco({pagar(bob, carol, 50)}, t + 20);     // bloco 3
    l.bloco({pagar(carol, alice, 25)}, t + 30);   // bloco 4
    return l;
}

static void recalcularHashesAPartirDe(vector<Bloco> &c, size_t i) {
    for (; i < c.size(); i++) {
        if (i > 0) c[i].hashAnterior = c[i - 1].hash;
        c[i].hash = calcularHashDoBloco(c[i]);
    }
}

static bool valida(const vector<Bloco> &c, string &erro) {
    Saldos s;
    return cadeiaValida(c, s, erro);
}

static void testeAdulteracao() {
    secao("ADULTERACAO DE HISTORICO");
    Ledger honesto = ledgerHonesto();
    string erro;
    CHECAR(valida(honesto.blocos, erro), "cadeia honesta e valida: " + erro);

    caso("mudar o valor sem recalcular nada -> hash invalido");
    {
        auto c = honesto.blocos;
        c[2].txs[0].valor = 1;
        CHECAR(!valida(c, erro) && erro.find("Bloco 2") != string::npos && erro.find("Hash inv") != string::npos, erro);
    }

    caso("recalcular so o hash do bloco adulterado -> elo com o proximo quebra");
    {
        // 'proponente' nao e assinado pelo usuario: so o encadeamento de hashes protege esse campo
        auto c = honesto.blocos;
        c[2].proponente = "Mordor";
        c[2].hash = calcularHashDoBloco(c[2]);
        CHECAR(!valida(c, erro) && erro.find("Bloco 3") != string::npos && erro.find("anterior") != string::npos, erro);
    }

    caso("recalcular TODOS os hashes -> a assinatura da alice nao confere");
    {
        auto c = honesto.blocos;
        c[2].txs[0].valor = 1;
        recalcularHashesAPartirDe(c, 2);
        CHECAR(!valida(c, erro) && erro.find("Assinatura inv") != string::npos, erro);
    }

    caso("desviar o pagamento para outra conta (destino trocado) -> assinatura invalida");
    {
        auto c = honesto.blocos;
        c[2].txs[0].destino = "mallory";
        recalcularHashesAPartirDe(c, 2);
        CHECAR(!valida(c, erro), "rejeitado: " + erro);
    }

    caso("apagar um bloco inteiro e religar a cadeia");
    {
        auto c = honesto.blocos;
        c.erase(c.begin() + 2);  // some o pagamento alice -> bob
        for (size_t i = 2; i < c.size(); i++) c[i].indice = static_cast<int>(i);
        recalcularHashesAPartirDe(c, 2);
        // bob ainda tinha 200, entao bob->carol 50 continua possivel: a cadeia fica VALIDA mas diferente!
        CHECAR(valida(c, erro), "a cadeia fica internamente valida: so a regra da MAIORIA pega isso (ver abaixo)");
        vector<vector<Bloco>> vizinhos(4, honesto.blocos);
        EscolhaDeCadeia e = escolherCadeiaPorApoio(criarBlocoGenesis(), c, true, vizinhos);
        CHECAR(e.mudou && e.cadeia.back().hash == honesto.blocos.back().hash, "a maioria devolve o pagamento apagado");
    }

    caso("trocar o genesis -> rejeitado");
    {
        auto c = honesto.blocos;
        c[0].proponente = "Mordor";
        recalcularHashesAPartirDe(c, 0);
        CHECAR(!valida(c, erro) && erro.find("nesis") != string::npos, erro);
    }

    caso("o DONO da conta reescreve o proprio passado (assinaturas e hashes validos)");
    // alice tem a chave, então consegue forjar uma cadeia toda válida em que nunca pagou o bob.
    // Só a regra da maioria (escolherCadeiaPorApoio) pega isso.
    vector<Bloco> forjada(honesto.blocos.begin(), honesto.blocos.begin() + 2);
    {
        Ledger l;
        l.blocos = forjada;
        cadeiaValida(l.blocos, l.estado, erro);
        Bloco b = l.montar({pagar(alice, mallory, 100)}, honesto.blocos[2].timestamp);  // em vez de pagar o bob
        l.anexar(b);
        l.bloco({pagar(bob, carol, 50)}, honesto.blocos[3].timestamp);
        l.bloco({pagar(carol, alice, 25)}, honesto.blocos[4].timestamp);
        forjada = l.blocos;
        CHECAR(valida(forjada, erro), "cadeia forjada e internamente valida: " + erro);
        CHECAR(forjada.size() == honesto.blocos.size(), "mesmo tamanho da honesta");
    }

    caso("no adulterado e corrigido pela maioria (4 vizinhos honestos)");
    {
        vector<vector<Bloco>> vizinhos(4, honesto.blocos);
        EscolhaDeCadeia e = escolherCadeiaPorApoio(criarBlocoGenesis(), forjada, true, vizinhos);
        CHECAR(e.mudou, "precisa trocar");
        CHECAR(e.primeiroBlocoDiferente == 2, "a divergencia comeca no bloco 2");
        CHECAR(e.cadeia.back().hash == honesto.blocos.back().hash, "fica com a cadeia honesta");
    }

    caso("no adulterado com 2 vizinhos fora do ar: 2 honestos ainda vencem (2 > 1)");
    {
        vector<vector<Bloco>> vizinhos(2, honesto.blocos);
        EscolhaDeCadeia e = escolherCadeiaPorApoio(criarBlocoGenesis(), forjada, true, vizinhos);
        CHECAR(e.mudou && e.cadeia.back().hash == honesto.blocos.back().hash, "corrigido");
    }

    caso("no honesto NAO adota a cadeia forjada de 1 vizinho adulterado");
    {
        vector<vector<Bloco>> vizinhos = {forjada, honesto.blocos, honesto.blocos, honesto.blocos};
        EscolhaDeCadeia e = escolherCadeiaPorApoio(criarBlocoGenesis(), honesto.blocos, true, vizinhos);
        CHECAR(!e.mudou, "continua com a propria cadeia");
    }

    caso("cadeia forjada MAIS LONGA de um vizinho nao vence");
    {
        Ledger l;
        l.blocos = forjada;
        cadeiaValida(l.blocos, l.estado, erro);
        for (int i = 0; i < 5; i++) l.bloco({pagar(mallory, alice, 1)}, honesto.blocos.back().timestamp + 100 + i);
        vector<vector<Bloco>> vizinhos = {l.blocos, honesto.blocos, honesto.blocos};
        EscolhaDeCadeia e = escolherCadeiaPorApoio(criarBlocoGenesis(), honesto.blocos, true, vizinhos);
        CHECAR(!e.mudou, "comprimento nao decide, a maioria decide");
    }

    caso("ledger corrompido em disco (cadeia invalida) e refeito pelos vizinhos");
    {
        auto c = honesto.blocos;
        c[3].txs[0].valor += 1000;  // igual ao comando 'adulterar' do terminal
        CHECAR(!valida(c, erro), "corrompida");
        vector<vector<Bloco>> vizinhos(3, honesto.blocos);
        EscolhaDeCadeia e = escolherCadeiaPorApoio(criarBlocoGenesis(), c, false, vizinhos);
        CHECAR(e.mudou && e.cadeia.size() == honesto.blocos.size() &&
               e.cadeia.back().hash == honesto.blocos.back().hash, "reconstruida");
    }
}

// =====================================================================
// 4) FALHA DE NÓS
// =====================================================================
static void testeFalhaDeNos() {
    secao("FALHA DE NOS");
    Ledger honesto = ledgerHonesto();
    const vector<Bloco> &cheia = honesto.blocos;           // 5 blocos
    vector<Bloco> atrasada(cheia.begin(), cheia.begin() + 2);  // nó que ficou fora do ar
    const Bloco g = criarBlocoGenesis();

    caso("quorum 3 de 5 tolera ate 2 nos caidos");
    {
        CHECAR(quorumMinimo == numeroServidores / 2 + 1, "quorum e maioria simples");
        CHECAR(numeroServidores - quorumMinimo == 2, "2 falhas toleradas");
        CHECAR(2 * quorumMinimo > numeroServidores, "dois quoruns sempre se cruzam (nao ha 2 maiorias disjuntas)");
        CHECAR(apoioMinimoParaAdotar == 2, "um bloco novo precisa de 2 vizinhos + eu");
    }

    caso("no que voltou depois de cair recupera os blocos perdidos (4 vizinhos)");
    {
        EscolhaDeCadeia e = escolherCadeiaPorApoio(g, atrasada, true, vector<vector<Bloco>>(4, cheia));
        CHECAR(e.mudou && e.cadeia.size() == cheia.size(), "alcanca a altura da rede");
        CHECAR(e.primeiroBlocoDiferente == 2, "so acrescenta, nao descarta nada");
    }

    caso("no volta com 2 outros ainda caidos (so 2 vizinhos respondem) -> sincroniza");
    {
        EscolhaDeCadeia e = escolherCadeiaPorApoio(g, atrasada, true, vector<vector<Bloco>>(2, cheia));
        CHECAR(e.mudou && e.cadeia.back().hash == cheia.back().hash, "2 vizinhos + eu = quorum");
    }

    caso("so 1 vizinho responde (3 caidos) -> nao adota blocos sem quorum");
    {
        EscolhaDeCadeia e = escolherCadeiaPorApoio(g, atrasada, true, {cheia});
        CHECAR(!e.mudou, "fica como esta e espera mais nos voltarem");
    }

    caso("nenhum vizinho responde -> nada muda");
    {
        EscolhaDeCadeia e = escolherCadeiaPorApoio(g, cheia, true, {});
        CHECAR(!e.mudou && e.cadeia.size() == cheia.size(), "mantem a cadeia");
    }

    caso("vizinhos em alturas diferentes: adota ate onde ha apoio de 2");
    {
        vector<Bloco> ate3(cheia.begin(), cheia.begin() + 4);
        vector<vector<Bloco>> vizinhos = {cheia, ate3, atrasada};
        EscolhaDeCadeia e = escolherCadeiaPorApoio(g, atrasada, true, vizinhos);
        CHECAR(e.cadeia.size() == 4, "blocos 2 e 3 tem 2 apoios, o bloco 4 so tem 1");
    }

    caso("no reinicia com ledger perdido/invalido e se refaz com 2 vizinhos");
    {
        auto lixo = cheia;
        lixo[1].hash = "corrompido";
        EscolhaDeCadeia e = escolherCadeiaPorApoio(g, lixo, false, vector<vector<Bloco>>(2, cheia));
        CHECAR(e.mudou && e.cadeia.back().hash == cheia.back().hash, "refeito");
    }

    caso("particao 1x1 sobre o proximo bloco (empate) -> nao adota nenhum");
    {
        Ledger a = honesto, b = honesto;
        a.bloco({pagar(alice, bob, 1)}, cheia.back().timestamp + 1);
        b.bloco({pagar(alice, carol, 1)}, cheia.back().timestamp + 1);
        EscolhaDeCadeia e = escolherCadeiaPorApoio(g, cheia, true, {a.blocos, b.blocos});
        CHECAR(!e.mudou, "sem maioria, ninguem vence");
    }

    caso("proponente caiu entre gravar e mandar os commits: o bloco orfao e descartado");
    {
        // O proponente gravou o bloco 5 e caiu antes dos PUT commit; nos vizinhos o bloco ficou
        // pendente, expirou (10 s) e a rede seguiu com outro bloco 5.
        Ledger proponente = honesto;
        proponente.bloco({pagar(alice, bob, 10)}, cheia.back().timestamp + 1);
        Ledger rede = honesto;
        rede.bloco({pagar(bob, alice, 10)}, cheia.back().timestamp + 2);
        EscolhaDeCadeia e = escolherCadeiaPorApoio(g, proponente.blocos, true, vector<vector<Bloco>>(4, rede.blocos));
        CHECAR(e.mudou && e.cadeia.back().hash == rede.blocos.back().hash, "proponente volta e adota o bloco da maioria");
        CHECAR(e.primeiroBlocoDiferente == 5, "descarta so o bloco orfao");
    }
}

int main() {
    testeGastoDuplo();
    testeItinerario();
    testeAdulteracao();
    testeFalhaDeNos();

    cout << "\n" << (verificacoes - falhas) << "/" << verificacoes << " verificacoes passaram\n";
    if (falhas) cout << falhas << " FALHA(S)\n";
    return falhas ? 1 : 0;
}
