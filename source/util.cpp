#include <cctype>
#include <iostream>
#include <sstream>

#include "util.hpp"
#include "assinatura.hpp"
#include "sha256.hpp"

using namespace std;

// Estado global
vector<NoDaRede> nosDaRede;
int meuId = 0;
string meuNome;
string caminhoLedger;

vector<Bloco> cadeia;
mutex mutexCadeia;

static mutex mutexLog; // Evita log misturado entre threads

void logar(const string &mensagem) {
    lock_guard<mutex> trava(mutexLog);
    cout << "[" << meuNome << "] " << mensagem << endl;
}

// Regras do LEDGER

// Evita caracteres que quebrariam o formato do texto que vai para o hash
bool nomeContaValido(const string &nome) {
    if (nome.empty() || nome.size() > 32) {
        return false;
    }

    for (char caractere : nome) {
        if (!isalnum(static_cast<unsigned char>(caractere)) && caractere != '_' && caractere != '-') {
            return false;
        }
    }
    return true;
}

// Cada campo entra no hash como "<tamanho>:<valor>;". Assim nenhum conteúdo (nem um 'detalhe' com
// ':' ou ';') consegue imitar a fronteira entre campos: dois blocos diferentes nunca viram o mesmo texto.
static void acrescentarCampoNoHash(ostringstream &saida, const string &valor) {
    saida << valor.size() << ':' << valor << ';';
}

// Texto do bloco que entra no SHA-256 (inclui tipo, detalhe, nonce e assinatura para evitar adulteração)
static string montarConteudoParaHash(const Bloco &bloco) {
    ostringstream saida;
    saida << "vaijunto-bloco-v2;";
    acrescentarCampoNoHash(saida, to_string(bloco.indice));
    acrescentarCampoNoHash(saida, to_string(bloco.timestamp));
    acrescentarCampoNoHash(saida, bloco.hashAnterior);
    acrescentarCampoNoHash(saida, bloco.proponente);
    acrescentarCampoNoHash(saida, to_string(bloco.txs.size()));

    for (const auto &tx : bloco.txs) {
        acrescentarCampoNoHash(saida, tx.tipo);
        acrescentarCampoNoHash(saida, tx.origem);
        acrescentarCampoNoHash(saida, tx.destino);
        acrescentarCampoNoHash(saida, to_string(tx.valor));
        acrescentarCampoNoHash(saida, tx.detalhe);
        acrescentarCampoNoHash(saida, to_string(tx.nonce));
        acrescentarCampoNoHash(saida, tx.assinatura);
    }

    return saida.str();
}

string calcularHashDoBloco(const Bloco &bloco) {
    return sha256Hex(montarConteudoParaHash(bloco));
}

// Contas de teste do gênesis. A chave delas sai de uma semente PÚBLICA, só para os testes
// (o terminal do cliente usa a mesma semente no comando "dar"). Em produção, o gênesis traria
// apenas chaves públicas geradas fora do código.
string sementeDaContaDeTeste(const string &conta) {
    return "vaijunto-conta-de-teste:" + conta;
}

// Bloco 0: igual em todos os nós. (A assinatura Ed25519 é determinística, então o hash também é.)
Bloco criarBlocoGenesis() {
    static const Bloco genesisPronto = [] {
        Bloco genesis;
        genesis.indice = 0;
        genesis.timestamp = 0;
        genesis.hashAnterior = "0";
        genesis.proponente = "SCP";

        // Emissão inicial para os testes terem saldo para transferir
        genesis.txs = {
            {"MINT", "SISTEMA", "passageiro1", 1000, "genesis", 0, ""},
            {"MINT", "SISTEMA", "passageiro2", 1000, "genesis", 0, ""}
        };

        // Cadastro das chaves públicas das duas contas de teste
        for (const string &conta : {string("passageiro1"), string("passageiro2")}) {
            assinatura::ParDeChaves chaves = assinatura::parDeChavesDaSemente(sementeDaContaDeTeste(conta));
            Transferencia cadastro{"CADASTRO", conta, "", 0, chaves.publica, 1, ""};
            assinarTransacao(cadastro, chaves.privada);
            genesis.txs.push_back(cadastro);
        }

        genesis.hash = calcularHashDoBloco(genesis);
        return genesis;
    }();
    return genesisPronto;
}

// AUTORIA DAS TRANSAÇÕES (autenticação por assinatura)

bool conferirAutoria(const Transferencia &tx, Estado &estado, string &erro) {
    bool ehCadastro = (tx.tipo == "CADASTRO");
    string chavePublica;

    if (ehCadastro) {
        if (!tx.destino.empty() || !assinatura::ehHex(tx.detalhe, 64)) {
            erro = "Cadastro inválido (destino vazio e detalhe = chave pública com 64 caracteres hex)";
            return false;
        }
        if (estado.chaves.count(tx.origem)) {
            erro = "Conta já cadastrada: " + tx.origem;
            return false;
        }
        chavePublica = tx.detalhe;
    } else {
        auto entradaChave = estado.chaves.find(tx.origem);
        if (entradaChave == estado.chaves.end()) {
            erro = "Conta sem chave cadastrada: " + tx.origem;
            return false;
        }
        chavePublica = entradaChave->second;
    }

    auto entradaNonces = estado.noncesUsados.find(tx.origem);
    if (entradaNonces != estado.noncesUsados.end() && entradaNonces->second.count(tx.nonce)) {
        erro = "Nonce repetido: essa transação (ou outra com o mesmo nonce) já foi registrada";
        return false;
    }

    if (!assinatura::verificar(chavePublica, mensagemDaTransacao(tx), tx.assinatura)) {
        erro = "Assinatura inválida: " + tx.origem;
        return false;
    }

    estado.noncesUsados[tx.origem].insert(tx.nonce);
    if (ehCadastro) estado.chaves[tx.origem] = chavePublica;
    return true;
}

// OPERAÇÕES DE CARONA
// Cada operação é uma transação com um 'tipo' conhecido. O ledger guarda só as transações;
// quem é a carona X, quantas vagas ela tem e quais reservas existem é refeito ao validar a cadeia.
//
//   CARONA            destino vazio; detalhe "de|para|vagas|preco|partida|chegada|saida"
//                     (partida/chegada em HHMM; saida = instante da partida em segundos Unix, conferido contra partida)
//   RESERVA           destino = id da carona
//   CANCELAR_RESERVA  destino = id da reserva (só quem reservou; reserva que faz parte de um itinerário
//                     não pode ser cancelada avulsa: use CANCELAR_ITINERARIO)
//   RESERVA_ITINERARIO   destino vazio; detalhe = ids das caronas em ordem, separados por vírgula ("C2-0,C2-1").
//                     TUDO OU NADA: ou todos os trechos são reservados nesta transação, ou nenhum é.
//   CANCELAR_ITINERARIO  destino = id do itinerário ("I3-0"; só quem reservou): cancela todos os trechos ainda ativos
//   CANCELAR_CARONA   destino = id da carona (só o motorista): devolve os tokens de todos
//   CONCLUIR_CARONA   destino = id da carona (só o motorista): libera os tokens guardados
//
// Nenhuma move tokens pelo campo 'valor' (fica 0): o preço sai da própria carona.
// Os ids nascem da posição no ledger ("C12-0" = carona do bloco 12, transação 0).
// Assim todos os nós chegam ao mesmo id sem precisar combinar nada.

static bool ehOperacaoDeCarona(const string &tipo) {
    return tipo == "CARONA" || tipo == "RESERVA" || tipo == "CANCELAR_RESERVA" ||
           tipo == "CANCELAR_CARONA" || tipo == "CONCLUIR_CARONA" ||
           tipo == "RESERVA_ITINERARIO" || tipo == "CANCELAR_ITINERARIO";
}

static vector<string> separarCampos(const string &texto, char separador) {
    vector<string> campos;
    string campo;
    istringstream fluxo(texto);
    while (getline(fluxo, campo, separador)) {
        campos.push_back(campo);
    }
    return campos;
}

// Aceita só números inteiros completos ("12abc" é inválido)
static bool lerNumero(const string &texto, long long &valor) {
    if (texto.empty()) {
        return false;
    }

    try {
        size_t usados = 0;
        valor = stoll(texto, &usados);
        return usados == texto.size();
    } catch (...) {
        return false;
    }
}

vector<string> idsDoItinerario(const string &detalhe) {
    vector<string> ids;
    string campo;
    istringstream fluxo(detalhe);
    while (getline(fluxo, campo, ',')) {
        if (!nomeContaValido(campo)) {
            return {};
        }
        ids.push_back(campo);
    }
    // "C1,C2," termina com campo vazio, que o getline não devolve: trata como inválido
    if (!detalhe.empty() && detalhe.back() == ',') {
        return {};
    }
    return ids;
}

bool horarioValido(long long hhmm) {
    return hhmm >= 0 && hhmm / 100 < 24 && hhmm % 100 < 60;
}

long long minutosDoDia(long long hhmm) {
    return (hhmm / 100) * 60 + hhmm % 100;
}

long long instanteDeChegada(long long saida, long long partida, long long chegada) {
    return saida + (minutosDoDia(chegada) - minutosDoDia(partida)) * 60;
}

long long instanteDeChegada(const Carona &carona) {
    return instanteDeChegada(carona.saida, carona.partida, carona.chegada);
}

// Regra única de retenção, usada por todos os nós. A divisão é inteira: o arredondamento sobra para o passageiro.
long long retencaoDoCancelamento(long long valor, long long antecedenciaSegundos) {
    int percentual = 0;
    if (antecedenciaSegundos < antecedenciaDoCancelamentoTardioSegundos) {
        percentual = percentualRetidoNoCancelamentoTardio;
    } else if (antecedenciaSegundos < antecedenciaSemRetencaoSegundos) {
        percentual = percentualRetidoNoCancelamentoProximo;
    }
    return valor * percentual / 100;
}

bool cancelamentoTardio(long long antecedenciaSegundos) {
    return antecedenciaSegundos < antecedenciaDoCancelamentoTardioSegundos;
}

static bool criarCarona(const Transferencia &tx, const string &idCarona, long long agora, Saldos &estado, string &erro) {
    long long vagas = 0, preco = 0, partida = 0, chegada = 0, saida = 0;
    vector<string> campos = separarCampos(tx.detalhe, '|');

    // As cidades seguem a mesma regra de caracteres dos nomes de conta
    if (!tx.destino.empty() || campos.size() != 7 ||
        !nomeContaValido(campos[0]) || !nomeContaValido(campos[1]) ||
        !lerNumero(campos[2], vagas) || !lerNumero(campos[3], preco) ||
        !lerNumero(campos[4], partida) || !lerNumero(campos[5], chegada) || !lerNumero(campos[6], saida)) {
        erro = "Carona inválida (use de|para|vagas|preco|partida|chegada|saida)";
        return false;
    }

    if (campos[0] == campos[1]) {
        erro = "Origem e destino da carona são iguais";
        return false;
    }

    if (vagas <= 0 || vagas > 100 || preco < 0 || !horarioValido(partida) || !horarioValido(chegada) ||
        minutosDoDia(chegada) <= minutosDoDia(partida)) {
        erro = "Carona inválida: vagas, preço ou horários (HHMM, chegada depois da saída) fora do permitido";
        return false;
    }

    // A saída em segundos Unix precisa bater com o horário HHMM no fuso do consórcio. Sem essa conferência
    // o motorista poderia mostrar um horário ao passageiro e valer outro nas regras de cancelamento.
    long long segundosDoDia = (((saida + fusoDoConsorcioSegundos) % 86400) + 86400) % 86400;
    if (segundosDoDia % 60 != 0 || segundosDoDia / 60 != minutosDoDia(partida)) {
        erro = "A saída informada não bate com o horário de partida (HHMM no fuso do consórcio, UTC-3)";
        return false;
    }
    if (saida <= agora) {
        erro = "A saída da carona precisa ser no futuro";
        return false;
    }
    if (saida > agora + maximoAntecedenciaDeUmaCaronaSegundos) {
        erro = "A saída da carona está distante demais (máximo de 1 ano)";
        return false;
    }

    Carona carona;
    carona.id = idCarona;
    carona.motorista = tx.origem;
    carona.de = campos[0];
    carona.para = campos[1];
    carona.vagas = static_cast<int>(vagas);
    carona.vagasLivres = carona.vagas;
    carona.preco = preco;
    carona.partida = partida;
    carona.chegada = chegada;
    carona.saida = saida;

    estado.caronas[idCarona] = carona;
    return true;
}

// Tira os tokens do passageiro e os guarda na reserva (sem passar pelo motorista ainda)
static bool reservarCarona(const Transferencia &tx, const string &idReserva, long long agora, Saldos &estado, string &erro) {
    auto entradaCarona = estado.caronas.find(tx.destino);
    if (entradaCarona == estado.caronas.end()) {
        erro = "Carona inexistente: " + tx.destino;
        return false;
    }

    Carona &carona = entradaCarona->second;
    if (carona.estado != "ABERTA") {
        erro = "Carona não está aberta: " + carona.id;
        return false;
    }

    if (agora >= carona.saida) {
        erro = "A carona já saiu: não dá mais para reservar";
        return false;
    }

    if (carona.motorista == tx.origem) {
        erro = "O motorista não pode reservar a própria carona";
        return false;
    }

    if (carona.vagasLivres <= 0) {
        erro = "Carona sem vagas: " + carona.id;
        return false;
    }

    for (const auto &entrada : estado.reservas) {
        const Reserva &existente = entrada.second;
        if (existente.carona == carona.id && existente.passageiro == tx.origem && existente.estado == "ATIVA") {
            erro = "Você já tem reserva nessa carona";
            return false;
        }
    }

    auto entradaSaldo = estado.find(tx.origem);
    long long saldoOrigem = (entradaSaldo == estado.end()) ? 0 : entradaSaldo->second;
    if (saldoOrigem < carona.preco) {
        erro = "Saldo insuficiente: " + tx.origem;
        return false;
    }

    if (carona.preco > 0) {
        estado[tx.origem] -= carona.preco;
    }
    carona.vagasLivres--;

    Reserva reserva;
    reserva.id = idReserva;
    reserva.carona = carona.id;
    reserva.passageiro = tx.origem;
    reserva.valor = carona.preco;
    estado.reservas[idReserva] = reserva;
    return true;
}

// Reserva VÁRIAS caronas (um itinerário) numa única transação: tudo ou nada.
// Não precisa desfazer nada em caso de falha: aplicarTransacoes trabalha numa cópia do estado e só a
// confirma se TODAS as transações do bloco passarem. Aqui basta devolver false no primeiro problema.
static bool reservarItinerario(const Transferencia &tx, const string &posicaoNoLedger, long long agora,
                               Saldos &estado, string &erro) {
    vector<string> idsCaronas = idsDoItinerario(tx.detalhe);
    if (!tx.destino.empty() || idsCaronas.empty() || idsCaronas.size() > maximoTrechosPorReserva) {
        erro = "Itinerário inválido (destino vazio e detalhe = de 1 a " + to_string(maximoTrechosPorReserva) +
               " ids de carona separados por vírgula)";
        return false;
    }

    string idItinerario = "I" + posicaoNoLedger;
    Carona anterior;
    bool temAnterior = false;

    for (size_t i = 0; i < idsCaronas.size(); i++) {
        string rotulo = "Trecho " + to_string(i + 1) + " (" + idsCaronas[i] + "): ";

        auto entradaCarona = estado.caronas.find(idsCaronas[i]);
        if (entradaCarona == estado.caronas.end()) {
            erro = rotulo + "carona inexistente";
            return false;
        }

        // Os trechos precisam se encadear: sai de onde o anterior chegou, depois da chegada dele
        const Carona &carona = entradaCarona->second;
        if (temAnterior) {
            if (carona.de != anterior.para) {
                erro = rotulo + "os trechos não se conectam (o anterior chega em " + anterior.para +
                       " e este sai de " + carona.de + ")";
                return false;
            }
            if (carona.saida < instanteDeChegada(anterior)) {
                erro = rotulo + "conexão impossível (sai antes de o trecho anterior chegar)";
                return false;
            }
        }

        // Mesmas regras de uma reserva avulsa (vaga, saldo, motorista, reserva repetida)
        Transferencia trecho = tx;
        trecho.destino = idsCaronas[i];
        string idReserva = "R" + posicaoNoLedger + "-" + to_string(i);
        if (!reservarCarona(trecho, idReserva, agora, estado, erro)) {
            erro = rotulo + erro;
            return false;
        }
        estado.reservas[idReserva].itinerario = idItinerario;

        anterior = carona;
        temAnterior = true;
    }
    return true;
}

// Devolve os tokens guardados em uma reserva ativa ao passageiro
static void devolverReserva(Reserva &reserva, Saldos &estado) {
    if (reserva.valor > 0) {
        estado[reserva.passageiro] += reserva.valor;
    }
    reserva.estado = "CANCELADA";
}

// Cancela uma reserva ativa: devolve os tokens e, se a carona ainda estiver aberta, libera a vaga
static void liberarReserva(Reserva &reserva, Saldos &estado) {
    devolverReserva(reserva, estado);

    auto entradaCarona = estado.caronas.find(reserva.carona);
    if (entradaCarona != estado.caronas.end() && entradaCarona->second.estado == "ABERTA") {
        entradaCarona->second.vagasLivres++;
    }
}

// CANCELAMENTO PELO PASSAGEIRO, com as regras do consórcio aplicadas pela própria rede (e não pelo
// servidor que recebeu o pedido): a retenção depende só de dados do ledger (saída da carona e timestamp
// do bloco), então todos os nós chegam ao mesmo resultado. A parte retida vai para o motorista.
static bool cancelarReservaPeloPassageiro(Reserva &reserva, long long agora, Saldos &estado, string &erro) {
    auto entradaCarona = estado.caronas.find(reserva.carona);
    if (entradaCarona == estado.caronas.end()) {
        erro = "Carona da reserva não existe: " + reserva.carona;
        return false;
    }

    Carona &carona = entradaCarona->second;
    if (agora >= carona.saida) {
        erro = "A carona " + carona.id + " já saiu: não é mais possível cancelar essa reserva";
        return false;
    }

    long long antecedencia = carona.saida - agora;
    long long retido = retencaoDoCancelamento(reserva.valor, antecedencia);
    long long devolvido = reserva.valor - retido;

    if (devolvido > 0) {
        estado[reserva.passageiro] += devolvido;
    }
    if (retido > 0) {
        estado[carona.motorista] += retido;
    }

    reserva.estado = "CANCELADA";
    reserva.retido = retido;
    reserva.tardio = cancelamentoTardio(antecedencia);
    if (carona.estado == "ABERTA") {
        carona.vagasLivres++;
    }
    return true;
}

static bool cancelarReserva(const Transferencia &tx, long long agora, Saldos &estado, string &erro) {
    auto entradaReserva = estado.reservas.find(tx.destino);
    if (entradaReserva == estado.reservas.end() || entradaReserva->second.estado != "ATIVA") {
        erro = "Reserva inexistente ou já encerrada: " + tx.destino;
        return false;
    }

    Reserva &reserva = entradaReserva->second;
    if (reserva.passageiro != tx.origem) {
        erro = "Só quem fez a reserva pode cancelá-la";
        return false;
    }

    // Um trecho solto não pode sair de um itinerário: ele só vale inteiro
    if (!reserva.itinerario.empty()) {
        erro = "Esta reserva faz parte do itinerário " + reserva.itinerario + ": cancele o itinerário inteiro";
        return false;
    }

    return cancelarReservaPeloPassageiro(reserva, agora, estado, erro);
}

// Cancela de uma vez todos os trechos AINDA ATIVOS de um itinerário (os já concluídos ficam como estão)
static bool cancelarItinerario(const Transferencia &tx, long long agora, Saldos &estado, string &erro) {
    vector<Reserva *> ativas;
    bool existe = false;

    for (auto &entrada : estado.reservas) {
        Reserva &reserva = entrada.second;
        if (reserva.itinerario != tx.destino) {
            continue;
        }
        existe = true;

        if (reserva.passageiro != tx.origem) {
            erro = "Só quem fez a reserva pode cancelá-la";
            return false;
        }
        if (reserva.estado == "ATIVA") {
            ativas.push_back(&reserva);
        }
    }

    if (!existe || ativas.empty()) {
        erro = "Itinerário inexistente ou já encerrado: " + tx.destino;
        return false;
    }

    // Trecho que já saiu não pode mais ser cancelado: fica como está, para o motorista concluir
    vector<Reserva *> cancelaveis;
    for (Reserva *reserva : ativas) {
        auto entradaCarona = estado.caronas.find(reserva->carona);
        if (entradaCarona != estado.caronas.end() && entradaCarona->second.saida > agora) {
            cancelaveis.push_back(reserva);
        }
    }
    if (cancelaveis.empty()) {
        erro = "Nenhum trecho do itinerário pode mais ser cancelado: todos já saíram";
        return false;
    }

    for (Reserva *reserva : cancelaveis) {
        if (!cancelarReservaPeloPassageiro(*reserva, agora, estado, erro)) {
            return false;
        }
    }
    return true;
}

// Cancelar ou concluir encerra a carona e resolve TODAS as reservas ativas dela de uma vez
static bool encerrarCarona(const Transferencia &tx, bool concluida, long long agora, Saldos &estado, string &erro) {
    auto entradaCarona = estado.caronas.find(tx.destino);
    if (entradaCarona == estado.caronas.end() || entradaCarona->second.estado != "ABERTA") {
        erro = "Carona inexistente ou já encerrada: " + tx.destino;
        return false;
    }

    Carona &carona = entradaCarona->second;
    if (carona.motorista != tx.origem) {
        erro = "Só o motorista pode encerrar a carona";
        return false;
    }

    // Os tokens só vão para o motorista depois de a viagem terminar (horário de chegada)
    if (concluida && agora < instanteDeChegada(carona)) {
        erro = "A viagem ainda não chegou ao horário previsto de chegada: só pode ser concluída depois dele";
        return false;
    }

    set<string> itinerariosDesfeitos;   // itinerários que perdem um trecho porque o motorista cancelou

    for (auto &entrada : estado.reservas) {
        Reserva &reserva = entrada.second;
        if (reserva.carona != carona.id || reserva.estado != "ATIVA") {
            continue;
        }

        if (concluida) {
            if (reserva.valor > 0) {
                estado[carona.motorista] += reserva.valor;
            }
            reserva.estado = "CONCLUIDA";
        } else {
            devolverReserva(reserva, estado);
            if (!reserva.itinerario.empty()) {
                itinerariosDesfeitos.insert(reserva.itinerario);
            }
        }
    }

    carona.estado = concluida ? "CONCLUIDA" : "CANCELADA";
    carona.vagasLivres = 0;
    if (!concluida) {
        carona.canceladaTardiamente = cancelamentoTardio(carona.saida - agora);
    }

    // Sem um dos trechos o itinerário não serve ao passageiro: os trechos que ainda estavam ativos
    // também são desfeitos, e os tokens voltam. (Trechos já concluídos continuam pagos.)
    for (auto &entrada : estado.reservas) {
        Reserva &reserva = entrada.second;
        if (reserva.estado != "ATIVA" || !itinerariosDesfeitos.count(reserva.itinerario)) {
            continue;
        }
        // Trecho que já saiu não é desfeito (o passageiro já viajou nele)
        auto entradaOutra = estado.caronas.find(reserva.carona);
        if (entradaOutra != estado.caronas.end() && entradaOutra->second.saida > agora) {
            liberarReserva(reserva, estado);
        }
    }
    return true;
}

static bool executarOperacaoDeCarona(const Transferencia &tx, const string &posicaoNoLedger, long long agora,
                                     Saldos &estado, string &erro) {
    if (tx.tipo == "CARONA") {
        return criarCarona(tx, "C" + posicaoNoLedger, agora, estado, erro);
    }

    // O destino do itinerário é vazio (as caronas vão no detalhe), então vem antes da checagem de identificador
    if (tx.tipo == "RESERVA_ITINERARIO") {
        return reservarItinerario(tx, posicaoNoLedger, agora, estado, erro);
    }

    // As demais apontam para uma carona ou reserva já existente
    if (!nomeContaValido(tx.destino)) {
        erro = "Identificador inválido: " + tx.destino;
        return false;
    }

    if (tx.tipo == "RESERVA") {
        return reservarCarona(tx, "R" + posicaoNoLedger, agora, estado, erro);
    }
    if (tx.tipo == "CANCELAR_RESERVA") {
        return cancelarReserva(tx, agora, estado, erro);
    }
    if (tx.tipo == "CANCELAR_ITINERARIO") {
        return cancelarItinerario(tx, agora, estado, erro);
    }
    return encerrarCarona(tx, tx.tipo == "CONCLUIR_CARONA", agora, estado, erro);
}

bool aplicarTransacoes(const vector<Transferencia> &txs, int indice, long long timestamp, Saldos &saldos,
                       string &erro, int primeiraPosicao) {
    if (txs.empty()) {
        erro = "Sem transações";
        return false;
    }

    // Cópia temporária: se a 2ª tx falhar, a 1ª não suja o estado
    Saldos saldosTemporarios = saldos;

    for (size_t i = 0; i < txs.size(); i++) {
        const Transferencia &tx = txs[i];
        string posicaoNoLedger = to_string(indice) + "-" + to_string(primeiraPosicao + static_cast<int>(i));

        if (!nomeContaValido(tx.origem)) {
            erro = "Origem inválida: " + tx.origem;
            return false;
        }

        if (tx.valor < 0) {
            erro = "Valor inválido";
            return false;
        }

        // Emissão inicial permitida apenas no Bloco 0
        if (tx.origem == "SISTEMA") {
            if (indice != 0 || tx.valor <= 0 || !nomeContaValido(tx.destino)) {
                erro = "Emissão inválida";
                return false;
            }

            saldosTemporarios[tx.destino] += tx.valor;
            continue;
        }

        // Daqui para baixo, só o dono da conta pode ter mandado a transação
        if (!conferirAutoria(tx, saldosTemporarios, erro)) {
            return false;
        }

        // Cadastro de chave pública (já registrada em conferirAutoria)
        if (tx.tipo == "CADASTRO") {
            if (tx.valor != 0) {
                erro = "Cadastro não move tokens";
                return false;
            }
            continue;
        }

        // Caronas e reservas
        if (ehOperacaoDeCarona(tx.tipo)) {
            if (tx.valor != 0) {
                erro = "Operação de carona não move tokens pelo campo valor";
                return false;
            }

            if (!executarOperacaoDeCarona(tx, posicaoNoLedger, timestamp, saldosTemporarios, erro)) {
                return false;
            }
            continue;
        }

        // Registro sem movimentação financeira (ex: AVALIACAO)
        if (tx.valor == 0) {
            if (!tx.destino.empty() && !nomeContaValido(tx.destino)) {
                erro = "Destino inválido: " + tx.destino;
                return false;
            }
            continue;
        }

        // Transferência normal de tokens (valor > 0)
        if (!nomeContaValido(tx.destino) || tx.origem == tx.destino) {
            erro = "Contas inválidas: " + tx.origem + " -> " + tx.destino;
            return false;
        }

        auto entradaOrigem = saldosTemporarios.find(tx.origem);
        long long saldoOrigem = (entradaOrigem == saldosTemporarios.end()) ? 0 : entradaOrigem->second;

        if (saldoOrigem < tx.valor) {
            erro = "Saldo insuficiente: " + tx.origem;
            return false;
        }

        saldosTemporarios[tx.origem] -= tx.valor;
        saldosTemporarios[tx.destino] += tx.valor;
    }

    saldos = move(saldosTemporarios);
    return true;
}

bool blocoValidoApos(const Bloco &anterior, const Bloco &bloco, Saldos &saldos, string &erro) {
    if (bloco.indice != anterior.indice + 1) {
        erro = "Índice inválido";
        return false;
    }

    if (bloco.hashAnterior != anterior.hash) {
        erro = "Hash anterior inválido";
        return false;
    }

    if (calcularHashDoBloco(bloco) != bloco.hash) {
        erro = "Hash inválido";
        return false;
    }

    // O tempo nunca anda para trás na cadeia (quem propõe usa max(relógio, bloco anterior)). Quem VOTA
    // ainda confere o relógio (prepararBloco); aqui não dá, para a cadeia continuar válida daqui a anos.
    if (bloco.timestamp < anterior.timestamp) {
        erro = "Timestamp anterior ao do bloco anterior";
        return false;
    }

    return aplicarTransacoes(bloco.txs, bloco.indice, bloco.timestamp, saldos, erro);
}

bool cadeiaValida(const vector<Bloco> &cadeiaVerificada, Saldos &saldos, string &erro) {
    saldos = Estado{};

    if (cadeiaVerificada.empty()) {
        erro = "Cadeia vazia";
        return false;
    }

    Bloco genesis = criarBlocoGenesis();
    if (cadeiaVerificada[0].hash != genesis.hash ||
        cadeiaVerificada[0].hash != calcularHashDoBloco(cadeiaVerificada[0])) {
        erro = "Gênesis diferente";
        return false;
    }

    if (!aplicarTransacoes(cadeiaVerificada[0].txs, 0, cadeiaVerificada[0].timestamp, saldos, erro)) {
        return false;
    }

    for (size_t i = 1; i < cadeiaVerificada.size(); i++) {
        if (!blocoValidoApos(cadeiaVerificada[i - 1], cadeiaVerificada[i], saldos, erro)) {
            erro = "Bloco " + to_string(i) + ": " + erro;
            return false;
        }
    }
    return true;
}
