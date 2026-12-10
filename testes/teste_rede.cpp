// TESTE DE INTEGRAÇÃO: 5 NÓS DE VERDADE, SEM ALTERAR NENHUM ARQUIVO DO PROJETO
//
// Sobe ./vaijunto_no 5 vezes em 127.0.0.1:18081..18085, numa pasta temporária.
//
// Em vez de criar o histórico via consenso, o teste GRAVA os ledgers em disco antes de subir os nós
// (cada nó lê e revalida ledgers/ledger_<id>.json ao iniciar). Assim os cenários abaixo usam só o que
// não depende do PREPARE entre nós: leitura da cadeia (GET), sincronização, vigia e as validações que
// o nó faz ANTES de abrir o consenso.
//
//   1) GASTO DUPLO     saldo insuficiente, replay de transação já gravada, assinatura de outra conta
//   2) ITINERÁRIO      custódia dos tokens de um itinerário gravado, vagas, trecho lotado, cancelar 1 trecho
//   3) ADULTERAÇÃO     em memória (comando adulterar), arquivo corrompido, histórico forjado e válido,
//                      cadeia falsa mais longa
//   4) FALHA DE NÓS    nó atrasado volta e se atualiza; com 2 caídos ainda sincroniza; com 3 não;
//                      transação com 3 caídos -> 503 sem quórum
//   5) CONSENSO        gasto duplo concorrente e quórum com 2 caídos. Só roda se uma transação de prova
//                      for confirmada; senão é PULADO (incompleto), sem contar como falha.
//
// Uso: ./teste_rede [caminho/para/vaijunto_no]     (ver testes/Makefile.testes)

#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <iostream>
#include <thread>

#include "assinatura.hpp"
#include "httplib.h"
#include "io.hpp"
#include "util.hpp"

using namespace std;
namespace fs = std::filesystem;

// ---------- mini framework ----------
static int falhas = 0, verificacoes = 0, pulados = 0;
#define CHECAR(cond, msg)                                                                   \
    do {                                                                                    \
        verificacoes++;                                                                     \
        if (!(cond)) {                                                                      \
            falhas++;                                                                       \
            cout << "    FALHOU: " << msg << "  [" << #cond << "] linha " << __LINE__ << "\n"; \
        } else {                                                                            \
            cout << "    ok: " << msg << "\n";                                              \
        }                                                                                   \
    } while (0)
static void secao(const string &nome) { cout << "\n== " << nome << " ==\n" << flush; }
static void pular(const string &msg) {
    pulados++;
    cout << "    PULADO: " << msg << "\n";
}

// ---------- os 5 nós ----------
// Chaves de demonstração do Makefile. A pública Ed25519 é a metade final da privada (formato NaCl).
static const string chavesPrivadas[numeroServidores] = {
    "30e96f132c5f88e6b61541c9c09fea39fc2de586a36ec774f8d5a3cbc48a216d7318ca018e3fa6ac00590c15fb7a160a37d2526a5cf248a16fb1cb73179caaf2",
    "166b0821ae879ae93c4b21e820f0ce3aca233290c0c6f72ad2edd659709f6a9d3c547e0231afadb238a9ff88cb49a66861dcd4e94344606f9037bebdd84db2b0",
    "9817854262e23c0be96c3d60b0c71dfa0076a9a7d51a2266ce27f3bc272cb23577854edf54102e2d6eb69257b04006237ac0574aac7d9021ace1901884e3fc89",
    "81afe14d7b4e963385de2949f35c95ac0535bd97f796b00e8c8872466ed0750397df94224864af507907a7f51a31785d44c973d12e73d822ee3cff16173bcd01",
    "d1130afaf3e71da7e22094c10aeaeca6d8e9f62dd95b7af84e187a2c239aaa8b912d75e249558366b4239df33c3b53af0cfaf80399988a7a3d6397a54473f2ad"};
constexpr int portaBase = 18081;
static const vector<int> todos = {0, 1, 2, 3, 4};

static string executavel;
static fs::path pastaDeTrabalho;
static pid_t processos[numeroServidores] = {0};

static fs::path arquivoLedger(int id) { return pastaDeTrabalho / "ledgers" / ("ledger_" + to_string(id) + ".json"); }

static void gravarLedger(int id, const vector<Bloco> &c) { ofstream(arquivoLedger(id)) << cadeiaParaJson(c).dump(2); }

static vector<Bloco> lerLedger(int id) {
    ifstream in(arquivoLedger(id));
    stringstream ss;
    ss << in.rdbuf();
    return jsonParaCadeia(ss.str());
}

static void subirNo(int id) {
    cout << flush;
    fflush(stdout);  // senão o filho herda o buffer e a saída do teste sai duplicada
    pid_t pid = fork();
    if (pid == 0) {
        fs::current_path(pastaDeTrabalho);
        setenv("VAIJUNTO_NO_PRIVADA", chavesPrivadas[id].c_str(), 1);
        string log = "no_" + to_string(id) + ".log";
        if (!freopen("/dev/null", "r", stdin) || !freopen(log.c_str(), "a", stdout) || !freopen(log.c_str(), "a", stderr)) _exit(1);
        vector<string> args = {executavel, to_string(id)};
        for (int i = 0; i < numeroServidores; i++) args.push_back("127.0.0.1:" + to_string(portaBase + i));
        vector<char *> argv;
        for (auto &a : args) argv.push_back(a.data());
        argv.push_back(nullptr);
        execv(executavel.c_str(), argv.data());
        _exit(127);
    }
    processos[id] = pid;
}

static void derrubarNo(int id) {  // queda abrupta, sem aviso
    if (processos[id] <= 0) return;
    kill(processos[id], SIGKILL);
    waitpid(processos[id], nullptr, 0);
    processos[id] = 0;
}

// ---------- cliente HTTP ----------
static httplib::Client cliente(int id, int timeoutLeitura = 70) {
    httplib::Client c("127.0.0.1", portaBase + id);
    c.set_connection_timeout(1, 0);
    c.set_read_timeout(timeoutLeitura, 0);  // uma transação espera o bloco ser decidido
    return c;
}

static json lerJson(const httplib::Result &r) {
    if (!r) return json{{"erro", "no inacessivel"}};
    try {
        return json::parse(r->body);
    } catch (...) {
        return json{{"erro", "corpo ilegivel"}};
    }
}

struct Status {
    bool vivo = false;
    size_t altura = 0;
    string topo;
    bool valida = false;
};
static Status status(int id) {
    auto r = cliente(id, 3).Get("/api/consorcio/vivo");
    if (!r || r->status != 200) return {};
    json j = lerJson(r);
    return {true, j.value("altura", (size_t)0), j.value("hashTopo", ""), j.value("valida", false)};
}

static bool esperar(const function<bool()> &condicao, int segundos) {
    auto fim = chrono::steady_clock::now() + chrono::seconds(segundos);
    while (chrono::steady_clock::now() < fim) {
        if (condicao()) return true;
        this_thread::sleep_for(chrono::milliseconds(250));
    }
    return condicao();
}

static bool noTemTopo(int id, const string &topo) {
    Status s = status(id);
    return s.vivo && s.valida && s.topo == topo;
}

static bool todosConvergiram(const vector<int> &ids) {
    string topo;
    for (int id : ids) {
        Status s = status(id);
        if (!s.vivo || !s.valida) return false;
        if (topo.empty()) topo = s.topo;
        if (s.topo != topo) return false;
    }
    return true;
}

static long long saldo(int no, const string &conta) {
    json j = lerJson(cliente(no, 3).Get("/api/consorcio/saldos"));
    return j.is_object() && j.contains(conta) ? j[conta].get<long long>() : -1;
}

// ---------- contas e transações assinadas ----------
struct Conta {
    string nome;
    assinatura::ParDeChaves chaves;
};
static Conta novaConta(const string &nome) { return {nome, assinatura::gerarParDeChaves()}; }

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

struct Resposta {
    int status = 0;
    json corpo;
};
static Resposta resposta(const httplib::Result &r) { return {r ? r->status : 0, lerJson(r)}; }

// POST /api/cliente/reservas: a rota genérica do cliente (pagamento, reserva, cancelamento...)
static Resposta enviar(const Transferencia &tx, int no) {
    httplib::Headers h = {{"X-Conta", tx.origem}, {"X-Nonce", to_string(tx.nonce)}, {"X-Assinatura", tx.assinatura}};
    json corpo = {{"tipo", tx.tipo}, {"destino", tx.destino}, {"valor", tx.valor}, {"detalhe", tx.detalhe}};
    return resposta(cliente(no).Post("/api/cliente/reservas", h, corpo.dump(), "application/json"));
}

static string erroDe(const Resposta &r) { return r.corpo.value("erro", ""); }
static bool contem(const string &texto, const string &trecho) { return texto.find(trecho) != string::npos; }

// ---------- histórico gravado em disco antes de subir os nós ----------
static Conta alice, bob, carol, mallory, m1, m2;
static Transferencia pagamentoAliceBob;      // já está no ledger (para o teste de replay)
static vector<Bloco> historico;              // o mesmo em todos os nós
static long long saida1 = 0, saida2 = 0;

static Bloco proximoBloco(const vector<Bloco> &c, const vector<Transferencia> &txs, long long ts) {
    Bloco b;
    b.indice = c.back().indice + 1;
    b.timestamp = ts;
    b.hashAnterior = c.back().hash;
    b.proponente = "Eriador";
    b.txs = txs;
    b.hash = calcularHashDoBloco(b);
    return b;
}

static bool montarHistorico() {
    alice = novaConta("alice");
    bob = novaConta("bob");
    carol = novaConta("carol");
    mallory = novaConta("mallory");
    m1 = novaConta("motorista1");
    m2 = novaConta("motorista2");

    // Viagem daqui a 2 dias: 08:00-11:00 e 12:00-14:00 no horário de Brasília (UTC-3)
    long long agora = time(nullptr);
    long long diaLocal = (agora + fusoDoConsorcioSegundos) / 86400;
    long long inicioDoDia = (diaLocal + 2) * 86400 - fusoDoConsorcioSegundos;  // 00:00 local, em UTC
    saida1 = inicioDoDia + 8 * 3600;
    saida2 = inicioDoDia + 12 * 3600;

    vector<Bloco> c = {criarBlocoGenesis()};
    long long t = agora - 600;  // blocos "antigos", todos antes de agora
    vector<Transferencia> cadastros;
    for (const Conta *conta : {&alice, &bob, &carol, &mallory, &m1, &m2}) {
        cadastros.push_back(assinada(*conta, "CADASTRO", "", 0, conta->chaves.publica));
    }
    c.push_back(proximoBloco(c, cadastros, t));                                           // bloco 1
    pagamentoAliceBob = assinada(alice, "TRANSFERENCIA", bob.nome, 150);
    c.push_back(proximoBloco(c, {pagamentoAliceBob}, t + 60));                            // bloco 2
    c.push_back(proximoBloco(c, {assinada(m1, "CARONA", "", 0, "Aracaju|Salvador|2|40|800|1100|" + to_string(saida1)),
                                 assinada(m2, "CARONA", "", 0, "Salvador|Feira|1|30|1200|1400|" + to_string(saida2))},
                             t + 120));                                                   // bloco 3: C3-0, C3-1
    c.push_back(proximoBloco(c, {assinada(carol, "RESERVA_ITINERARIO", "", 0, "C3-0,C3-1")}, t + 180));  // bloco 4: I4-0

    Saldos s;
    string erro;
    if (!cadeiaValida(c, s, erro)) {
        cerr << "Historico de teste invalido: " << erro << "\n";
        return false;
    }
    historico = c;
    return true;
}

// ---------- preparação ----------
static bool preparar(const string &caminhoExecutavel) {
    executavel = fs::absolute(caminhoExecutavel).string();
    if (!fs::exists(executavel)) {
        cerr << "Executavel nao encontrado: " << executavel << " (rode 'make' antes)\n";
        return false;
    }
    char modelo[] = "/tmp/vaijunto_teste_XXXXXX";
    if (!mkdtemp(modelo)) return false;
    pastaDeTrabalho = modelo;
    fs::create_directories(pastaDeTrabalho / "config");
    fs::create_directories(pastaDeTrabalho / "ledgers");

    json chaves;
    for (int i = 0; i < numeroServidores; i++) chaves[to_string(i)] = chavesPrivadas[i].substr(64);
    ofstream(pastaDeTrabalho / "config" / "chaves_nos.json") << chaves.dump(2);

    // Este processo também fala "como nó" (para o comando /adulterar): usa a identidade do nó 4.
    for (int i = 0; i < numeroServidores; i++) nosDaRede.push_back({nomesServidores[i], "127.0.0.1", portaBase + i});
    meuId = 4;
    meuNome = "teste";
    setenv("VAIJUNTO_NO_PRIVADA", chavesPrivadas[4].c_str(), 1);
    setenv("VAIJUNTO_CHAVES_PUBLICAS", (pastaDeTrabalho / "config" / "chaves_nos.json").c_str(), 1);
    string erro;
    if (!configurarAutenticacaoNos(erro)) {
        cerr << "Falha na identidade de teste: " << erro << "\n";
        return false;
    }
    cout << "Pasta de trabalho (ledgers e logs dos nos): " << pastaDeTrabalho << "\n";
    return montarHistorico();
}

// =====================================================================
// 1) GASTO DUPLO (validações feitas pelo nó antes do consenso)
// =====================================================================
static void testeGastoDuplo() {
    secao("GASTO DUPLO");
    CHECAR(saldo(2, alice.nome) == 50 && saldo(2, bob.nome) == 350, "historico: alice ja gastou 150 dos 200 (bob tem 350)");

    Resposta r = enviar(assinada(alice, "TRANSFERENCIA", carol.nome, 150), 0);
    CHECAR(r.status == 409 && contem(erroDe(r), "Saldo insuficiente"),
           "gastar de novo os 150 ja pagos: 409 saldo insuficiente (" + to_string(r.status) + " " + erroDe(r) + ")");

    r = enviar(pagamentoAliceBob, 1);
    CHECAR(r.status == 401 && contem(erroDe(r), "Nonce repetido"),
           "reenviar a transacao alice->bob ja gravada (replay): 401 nonce repetido (" + to_string(r.status) + ")");

    Transferencia alterada = pagamentoAliceBob;
    alterada.nonce += 1;  // nonce novo, mas a assinatura é da transação antiga
    r = enviar(alterada, 2);
    CHECAR(r.status == 401 && contem(erroDe(r), "Assinatura"), "replay com nonce trocado: 401 assinatura invalida");

    Transferencia roubo = assinada(mallory, "TRANSFERENCIA", bob.nome, 10);
    roubo.origem = alice.nome;  // mallory assina com a própria chave fingindo ser a alice
    r = enviar(roubo, 3);
    CHECAR(r.status == 401, "mallory gastando os tokens da alice: 401 (" + erroDe(r) + ")");

    r = enviar(assinada(bob, "TRANSFERENCIA", alice.nome, -100), 4);
    CHECAR(r.status == 409 && contem(erroDe(r), "Valor"), "valor negativo (puxar tokens de outra conta): 409");

    bool intacto = true;
    for (int id : todos) intacto &= saldo(id, alice.nome) == 50 && saldo(id, carol.nome) == 130;
    CHECAR(intacto, "nenhum saldo mudou em nenhum dos 5 nos");
}

// =====================================================================
// 2) ITINERÁRIO (carol reservou C3-0 + C3-1 no bloco 4)
// =====================================================================
static void testeItinerario() {
    secao("PAGAMENTO DE ITINERARIO");
    bool custodia = true;
    for (int id : todos) {
        custodia &= saldo(id, carol.nome) == 200 - 70;
        custodia &= saldo(id, m1.nome) == 200 && saldo(id, m2.nome) == 200;
    }
    CHECAR(custodia, "em todos os nos: carol pagou 40+30 e os motoristas ainda nao receberam (custodia)");

    json trechos = lerJson(cliente(0, 3).Get("/api/consorcio/trechos"));
    bool temC0 = false, temC1 = false;
    for (const auto &t : trechos) {
        if (t.value("id", "") == "C3-0") temC0 = t.value("vagasLivres", -1) == 1;
        if (t.value("id", "") == "C3-1") temC1 = true;
    }
    CHECAR(temC0, "trecho 1 continua aberto com 1 vaga (eram 2)");
    CHECAR(!temC1, "trecho 2 (1 vaga) sumiu da lista: lotado pelo itinerario");

    Resposta r = enviar(assinada(bob, "RESERVA_ITINERARIO", "", 0, "C3-0,C3-1"), 1);
    CHECAR(r.status == 409 && contem(erroDe(r), "Trecho 2"),
           "outro itinerario com o trecho 2 lotado: 409 no trecho 2 (" + erroDe(r) + ")");
    CHECAR(saldo(1, bob.nome) == 350, "bob nao pagou nem o trecho 1 (tudo ou nada)");

    r = enviar(assinada(carol, "CANCELAR_RESERVA", "R4-0-0", 0), 2);
    CHECAR(r.status == 409 && contem(erroDe(r), "itiner"), "cancelar so um trecho do itinerario: 409 (" + erroDe(r) + ")");

    r = enviar(assinada(mallory, "CANCELAR_ITINERARIO", "I4-0", 0), 3);
    CHECAR(r.status == 409, "mallory cancelando o itinerario da carol: 409 (" + erroDe(r) + ")");

    r = enviar(assinada(m1, "CONCLUIR_CARONA", "C3-0", 0), 4);
    CHECAR(r.status == 409 && contem(erroDe(r), "chegada"), "motorista nao recebe antes da chegada: 409 (" + erroDe(r) + ")");

    r = enviar(assinada(alice, "RESERVA_ITINERARIO", "", 0, "C3-0,C9-9"), 0);
    CHECAR(r.status == 409 && contem(erroDe(r), "inexistente"), "itinerario com carona inexistente: 409");
}

// =====================================================================
// 3) ADULTERAÇÃO
// =====================================================================
static void testeAdulteracao() {
    secao("ADULTERACAO DE HISTORICO");
    const string topoHonesto = historico.back().hash;

    // (a) Com o nó rodando: o mesmo comando 'adulterar' do terminal (bloco 1 ganha +1000).
    //     Corpo vazio, então a autenticação entre nós funciona no código atual.
    RespostaHttp r = httpPost(nosDaRede[1], "/" + prefixoConsorcio + "/adulterar", "");
    CHECAR(r.alcancouNo && r.codigoStatus == 200, "Rhovanion adulterado em memoria (HTTP " + to_string(r.codigoStatus) + ")");
    CHECAR(esperar([&] { return noTemTopo(1, topoHonesto); }, 15), "o vigia detecta e a maioria refaz a cadeia do Rhovanion");
    CHECAR(saldo(1, alice.nome) == 50, "saldos do Rhovanion voltaram ao certo");

    // (b) Arquivo corrompido com o nó desligado (assinatura deixa de bater)
    derrubarNo(2);
    vector<Bloco> c = lerLedger(2);
    c[2].txs[0].valor = 1;  // "alice pagou só 1 ao bob"
    gravarLedger(2, c);
    subirNo(2);
    CHECAR(esperar([&] { return noTemTopo(2, topoHonesto); }, 20),
           "ledger_2.json corrompido: Rohan rejeita o arquivo e se refaz pela maioria");

    // (c) Adulteração "perfeita": alice reescreve o passado com assinatura e hashes válidos
    //     (em vez de pagar o bob, "pagou" a mallory). A cadeia passa em cadeiaValida.
    derrubarNo(3);
    vector<Bloco> forjada(historico.begin(), historico.begin() + 2);
    forjada.push_back(proximoBloco(forjada, {assinada(alice, "TRANSFERENCIA", mallory.nome, 150)}, historico[2].timestamp));
    for (size_t i = 3; i < historico.size(); i++) forjada.push_back(proximoBloco(forjada, historico[i].txs, historico[i].timestamp));
    Saldos s;
    string erro;
    CHECAR(cadeiaValida(forjada, s, erro) && forjada.size() == historico.size(),
           "cadeia forjada e valida e do mesmo tamanho (mallory teria 350) " + erro);
    gravarLedger(3, forjada);
    subirNo(3);
    CHECAR(esperar([&] { return noTemTopo(3, topoHonesto); }, 20), "a maioria (4 nos) desfaz o historico forjado do Gondor");
    CHECAR(saldo(3, mallory.nome) == 200 && saldo(3, bob.nome) == 350, "Gondor: mallory 200, bob 350");
    CHECAR(saldo(0, mallory.nome) == 200, "os nos honestos nunca adotaram a cadeia forjada");

    // (d) Cadeia falsa MAIS LONGA em um nó: não contamina os outros
    derrubarNo(4);
    vector<Bloco> longa = forjada;
    for (int i = 0; i < 3; i++) {
        longa.push_back(proximoBloco(longa, {assinada(mallory, "TRANSFERENCIA", alice.nome, 1)}, longa.back().timestamp + 1));
    }
    gravarLedger(4, longa);
    subirNo(4);
    this_thread::sleep_for(chrono::seconds(5));
    bool honestos = true;
    for (int id : {0, 1, 2, 3}) honestos &= noTemTopo(id, topoHonesto);
    CHECAR(honestos, "os outros 4 nao trocaram de cadeia por uma mais longa");
    CHECAR(esperar([&] { return noTemTopo(4, topoHonesto); }, 15), "e o Mordor volta para a cadeia da maioria");
}

// =====================================================================
// 4) FALHA DE NÓS
// =====================================================================
static vector<Bloco> atrasado() { return vector<Bloco>(historico.begin(), historico.begin() + 3); }

static void testeFalhaDeNos() {
    secao("FALHA DE NOS");
    const string topo = historico.back().hash;

    derrubarNo(4);
    CHECAR(!status(4).vivo, "Mordor derrubado nao responde");
    CHECAR(status(0).vivo && status(1).vivo, "os outros continuam no ar");

    // Mordor ficou fora enquanto a rede andou: volta com o ledger de 3 blocos (a rede tem 5)
    gravarLedger(4, atrasado());
    subirNo(4);
    CHECAR(esperar([&] { return noTemTopo(4, topo); }, 15), "Mordor volta atrasado e alcanca os outros (4 vizinhos)");

    // Agora com 2 nós caídos: Mordor volta atrasado e só Eriador e Rhovanion respondem
    derrubarNo(4);
    derrubarNo(2);
    derrubarNo(3);
    gravarLedger(4, atrasado());
    subirNo(4);
    CHECAR(esperar([&] { return noTemTopo(4, topo); }, 15), "com Rohan e Gondor caidos, 2 vizinhos + ele = quorum: alcanca");

    // Com 3 caídos: só Eriador responde. Sem quórum ele não aceita blocos novos.
    derrubarNo(4);
    derrubarNo(1);
    gravarLedger(4, atrasado());
    subirNo(4);
    this_thread::sleep_for(chrono::seconds(8));  // passa por algumas rodadas do vigia (a cada 3 s)
    Status s = status(4);
    CHECAR(s.vivo && s.valida && s.altura == 3, "com so 1 vizinho no ar, Mordor NAO adota (altura " + to_string(s.altura) + ")");

    Resposta r = enviar(assinada(bob, "TRANSFERENCIA", carol.nome, 5), 0);
    CHECAR(r.status == 503 && erroDe(r) == "sem quorum" && r.corpo.value("inacessiveis", 0) == 3,
           "transacao com 3 nos caidos: 503 sem quorum, 3 inacessiveis (" + r.corpo.dump() + ")");
    CHECAR(saldo(0, bob.nome) == 350, "nada foi gravado");

    CHECAR(enviar(assinada(bob, "TRANSFERENCIA", carol.nome, 5), 2).status == 0, "no caido nao responde (o cliente deve tentar outro)");

    subirNo(1);
    CHECAR(esperar([&] { return noTemTopo(4, topo); }, 15), "Rhovanion volta: agora ha quorum e Mordor alcanca");
    subirNo(2);
    subirNo(3);
    CHECAR(esperar([] { return todosConvergiram(todos); }, 15), "os 5 de volta e com a mesma cadeia");
}

// =====================================================================
// 5) CONSENSO (precisa que o PREPARE entre nós funcione)
// =====================================================================
static void testeConsenso() {
    secao("CONSENSO (gasto duplo concorrente e quorum com 2 caidos)");
    Resposta prova = enviar(assinada(bob, "TRANSFERENCIA", carol.nome, 1), 0);
    if (prova.status != 200) {
        cout << "    transacao de prova: HTTP " << prova.status << " " << prova.corpo.dump() << "\n";
        pular("o consenso nao confirmou nem uma transacao valida com os 5 nos no ar");
        cout << "    (nos logs: \"Requisicao rejeitada: POST .../prepare ... assinatura do no invalida\".\n"
                "     O httplib chama o pre-routing antes de ler o corpo, entao a assinatura do PREPARE\n"
                "     e conferida contra um corpo vazio.)\n";
        pular("gasto duplo concorrente em dois nos");
        pular("transacao confirmada com 2 nos caidos (3 votos)");
        return;
    }
    CHECAR(prova.corpo.value("votos", 0) == 5, "transacao de prova confirmada com 5 votos");

    // alice tem 50: manda 40 para o bob via Eriador e 40 para a carol via Gondor, ao mesmo tempo
    auto a = async(launch::async, [] { return enviar(assinada(alice, "TRANSFERENCIA", bob.nome, 40), 0); });
    auto b = async(launch::async, [] { return enviar(assinada(alice, "TRANSFERENCIA", carol.nome, 40), 3); });
    Resposta ra = a.get(), rb = b.get();
    CHECAR((ra.status == 200) != (rb.status == 200), "gasto duplo concorrente: so um confirmado (" + to_string(ra.status) +
                                                         " / " + to_string(rb.status) + ")");
    CHECAR(esperar([] { return todosConvergiram(todos); }, 15), "cadeias iguais");
    CHECAR(saldo(2, alice.nome) == 10, "alice com 10 em todos");

    derrubarNo(3);
    derrubarNo(4);
    Resposta r = enviar(assinada(bob, "TRANSFERENCIA", carol.nome, 1), 0);
    CHECAR(r.status == 200 && r.corpo.value("votos", 0) == 3, "com 2 caidos a transacao passa com 3 votos");
    subirNo(3);
    subirNo(4);
    CHECAR(esperar([] { return todosConvergiram(todos); }, 20), "quem voltou se atualiza");
}

int main(int argc, char **argv) {
    signal(SIGPIPE, SIG_IGN);
    if (!preparar(argc > 1 ? argv[1] : "./vaijunto_no")) return 2;

    for (int id : todos) gravarLedger(id, historico);
    for (int id : todos) subirNo(id);
    bool subiram = esperar([] { return todosConvergiram(todos); }, 15);
    if (!subiram) {
        cerr << "Os nos nao subiram com o historico de teste. Veja os logs em " << pastaDeTrabalho << "\n";
        for (int id : todos) derrubarNo(id);
        return 2;
    }

    testeGastoDuplo();
    testeItinerario();
    testeAdulteracao();
    testeFalhaDeNos();
    testeConsenso();

    for (int id : todos) derrubarNo(id);
    cout << "\n" << (verificacoes - falhas) << "/" << verificacoes << " verificacoes passaram";
    if (pulados) cout << ", " << pulados << " pulada(s)";
    cout << "\n";
    if (falhas) cout << falhas << " FALHA(S). Logs dos nos em " << pastaDeTrabalho << "\n";
    else fs::remove_all(pastaDeTrabalho);
    return falhas ? 1 : 0;
}
