/*
 * Programa separado do nó: conversa com os nós pela API HTTP.
 *
 * Uso:
 *   ./vaijunto_cli                       (usa 127.0.0.1:8081 ... 8085)
 *   ./vaijunto_cli <end0> <end1> ...     (até 5 endereços host:porta, na ordem dos nós)
 *
 * Autenticação por ASSINATURA: o usuário só conhece conta e senha.
 *   criar <nome>    pede a senha, deriva a chave e registra a chave PÚBLICA no ledger
 *   usuario <nome>  pede a senha e confere com a chave pública que está no ledger
 * A chave privada é derivada da senha neste programa (igual ao site) e nunca é enviada ao nó:
 * o nó só recebe as assinaturas. passageiro1 e passageiro2 (contas de teste do gênesis) entram
 * com qualquer senha (a chave delas é pública).
 */
#include <cstdio>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include <termios.h>
#include <unistd.h>

#include "httplib.h"
#include "json.hpp"
#include "assinatura.hpp"
#include "util.hpp"

using namespace std;
using json = nlohmann::json;

struct Endereco {
    string host;
    int porta;
};

static vector<Endereco> nosDisponiveis;
static int indiceNoAtual = 0;
static string contaAtual;

struct Resposta {
    bool alcancouNo = false;
    int codigoStatus = 0;
    string corpo;
    string erroLocal;   // problema antes de falar com o nó (ex.: falta a chave privada)
};

// Chave privada (hex) de cada conta que entrou neste programa. Só existe na memória.
static map<string, string> chavesPrivadas;

constexpr size_t tamanhoMinimoSenha = 8;   // igual ao do site

static bool ehContaDeTeste(const string &conta) { return conta == "passageiro1" || conta == "passageiro2"; }

static string chavePrivadaDaConta(const string &conta, const string &senha) {
    if (ehContaDeTeste(conta)) return assinatura::parDeChavesDaSemente(sementeDaContaDeTeste(conta)).privada;
    return assinatura::parDeChavesDaSenha(conta, senha).privada;
}

static string semConsulta(const string &caminho) {
    return caminho.substr(0, caminho.find('?'));
}

// Descobre qual transação o nó vai montar a partir de uma escrita (mesmas regras do protocoloCliente.cpp)
static bool transacaoDaEscrita(const string &metodo, const string &caminho, const string &corpo,
                               const string &conta, Transferencia &tx) {
    string rota = semConsulta(caminho);
    const string caronas = "/api/cliente/caronas", reservas = "/api/cliente/reservas";
    const string itinerarios = "/api/cliente/itinerarios";
    tx = Transferencia();
    tx.origem = conta;

    if (metodo == "POST" && rota == caronas) {
        json t = json::parse(corpo, nullptr, false);
        if (t.is_discarded()) return false;
        tx.tipo = "CARONA";
        tx.detalhe = t.value("de", "") + "|" + t.value("para", "") + "|" + to_string(t.value("vagas", 0LL)) + "|" +
                     to_string(t.value("preco", 0LL)) + "|" + to_string(t.value("partida", 0LL)) + "|" +
                     to_string(t.value("chegada", 0LL)) + "|" + to_string(t.value("saida", 0LL));
        return true;
    }
    if (metodo == "POST" && rota == reservas) {
        json t = json::parse(corpo, nullptr, false);
        if (t.is_discarded()) return false;
        tx.tipo = t.value("tipo", "TRANSFERENCIA");
        tx.destino = t.value("destino", "");
        tx.valor = t.value("valor", 0LL);
        tx.detalhe = t.value("detalhe", "");
        return true;
    }
    if (metodo == "DELETE" && rota.rfind(caronas + "/", 0) == 0) {
        tx.tipo = "CANCELAR_CARONA";
        tx.destino = rota.substr(caronas.size() + 1);
        return true;
    }
    if (metodo == "DELETE" && rota.rfind(reservas + "/", 0) == 0) {
        tx.tipo = "CANCELAR_RESERVA";
        tx.destino = rota.substr(reservas.size() + 1);
        return true;
    }
    if (metodo == "POST" && rota == itinerarios) {
        json t = json::parse(corpo, nullptr, false);
        if (t.is_discarded() || !t.contains("caronas") || !t["caronas"].is_array()) return false;
        string ids;   // mesma regra do servidor: ids separados por vírgula, na ordem
        for (const auto &id : t["caronas"]) {
            if (!id.is_string()) return false;
            ids += (ids.empty() ? "" : ",") + id.get<string>();
        }
        tx.tipo = "RESERVA_ITINERARIO";
        tx.detalhe = ids;
        return true;
    }
    if (metodo == "DELETE" && rota.rfind(itinerarios + "/", 0) == 0) {
        tx.tipo = "CANCELAR_ITINERARIO";
        tx.destino = rota.substr(itinerarios.size() + 1);
        return true;
    }
    const string sufixoConcluir = "/concluir";
    if (metodo == "POST" && rota.rfind(caronas + "/", 0) == 0 && rota.size() > caronas.size() + 1 + sufixoConcluir.size() &&
        rota.compare(rota.size() - sufixoConcluir.size(), sufixoConcluir.size(), sufixoConcluir) == 0) {
        tx.tipo = "CONCLUIR_CARONA";
        tx.destino = rota.substr(caronas.size() + 1, rota.size() - caronas.size() - 1 - sufixoConcluir.size());
        return true;
    }
    return false;
}

// Quando 'conta' é informada, a chamada é ASSINADA com a chave dela (X-Conta + X-Timestamp/X-Nonce + X-Assinatura).
static Resposta chamar(int indiceNo, const string &metodo, const string &caminho,
                       const string &corpo = "", const string &conta = "") {
    const Endereco &no = nosDisponiveis[indiceNo];

    httplib::Headers cabecalhos;
    if (!conta.empty()) {
        auto entrada = chavesPrivadas.find(conta);
        if (entrada == chavesPrivadas.end()) {
            Resposta semChave;
            semChave.erroLocal = "Sem sessao de '" + conta + "'. Entre com: usuario " + conta;
            return semChave;
        }
        cabecalhos.emplace("X-Conta", conta);
        if (metodo == "GET") {
            long long agora = static_cast<long long>(time(nullptr));
            cabecalhos.emplace("X-Timestamp", to_string(agora));
            cabecalhos.emplace("X-Assinatura",
                               assinatura::assinar(entrada->second, mensagemDaRequisicao("GET", caminho, agora, conta)));
        } else {
            Transferencia tx;
            if (!transacaoDaEscrita(metodo, caminho, corpo, conta, tx)) {
                Resposta invalida;
                invalida.erroLocal = "Nao sei assinar essa requisicao: " + metodo + " " + caminho;
                return invalida;
            }
            assinarTransacao(tx, entrada->second);
            cabecalhos.emplace("X-Nonce", to_string(tx.nonce));
            cabecalhos.emplace("X-Assinatura", tx.assinatura);
        }
    }

    httplib::Client cliente(no.host, no.porta);
    cliente.set_connection_timeout(2, 0);
    cliente.set_read_timeout(15, 0);   // uma proposta espera os timeouts dos vizinhos

    httplib::Result resultado;
    if (metodo == "GET") resultado = cliente.Get(caminho, cabecalhos);
    else if (metodo == "POST") resultado = cliente.Post(caminho, cabecalhos, corpo, "application/json");
    else if (metodo == "PUT") resultado = cliente.Put(caminho, cabecalhos, corpo, "application/json");
    else resultado = cliente.Delete(caminho, cabecalhos);

    if (!resultado) return {};
    return {true, resultado->status, resultado->body, ""};
}

static Resposta chamarNoAtual(const string &metodo, const string &caminho,
                              const string &corpo = "", const string &conta = "") {
    return chamar(indiceNoAtual, metodo, caminho, corpo, conta);
}

// Lê uma senha sem mostrar o que é digitado
static string lerSenha(const string &rotulo = "Senha: ") {
    cout << rotulo << flush;

    termios original{};
    bool desligouEco = isatty(STDIN_FILENO) && tcgetattr(STDIN_FILENO, &original) == 0;
    if (desligouEco) {
        termios semEco = original;
        semEco.c_lflag &= ~static_cast<tcflag_t>(ECHO);
        tcsetattr(STDIN_FILENO, TCSANOW, &semEco);
    }

    string senha;
    getline(cin, senha);
    if (desligouEco) {
        tcsetattr(STDIN_FILENO, TCSANOW, &original);
        cout << "\n";
    }
    while (!senha.empty() && (senha.back() == '\r' || senha.back() == '\n')) senha.pop_back();
    return senha;
}

// Mostra status e corpo em JSON legível. Devolve o JSON (ou null se não for JSON).
static json mostrar(const Resposta &resposta, bool imprimirCorpo = true) {
    if (!resposta.erroLocal.empty()) {
        cout << resposta.erroLocal << "\n";
        return nullptr;
    }
    if (!resposta.alcancouNo) {
        cout << "No inacessivel (" << nosDisponiveis[indiceNoAtual].host << ":"
             << nosDisponiveis[indiceNoAtual].porta << ")\n";
        return nullptr;
    }

    json corpoJson = json::parse(resposta.corpo, nullptr, false);
    cout << "HTTP " << resposta.codigoStatus << "\n";
    if (imprimirCorpo) {
        if (corpoJson.is_discarded()) cout << resposta.corpo << "\n";
        else cout << corpoJson.dump(2) << "\n";
    }
    return corpoJson.is_discarded() ? json(nullptr) : corpoJson;
}

static string resumirTransacao(const json &tx) {
    string texto = "[" + tx.value("tipo", "?") + "] " + tx.value("origem", "?") + " -> " +
                   tx.value("destino", "") + " (" + to_string(tx.value("valor", 0LL)) + ")";
    string detalhe = tx.value("detalhe", "");
    if (!detalhe.empty()) texto += " '" + detalhe + "'";
    return texto;
}

static bool exigirConta() {
    if (contaAtual.empty()) {
        cout << "Escolha uma conta antes: usuario <nome> (ou criar <nome> para uma conta nova)\n";
        return false;
    }
    return true;
}

static bool lerValor(istringstream &argumentos, long long &valor) {
    string texto;
    if (!(argumentos >> texto)) return false;
    try {
        valor = stoll(texto);
        return valor >= 0;
    } catch (...) {
        return false;
    }
}

// Texto que sobrou da linha (usado como "detalhe")
static string restoDaLinha(istringstream &argumentos) {
    string resto;
    getline(argumentos, resto);
    size_t inicio = resto.find_first_not_of(' ');
    return inicio == string::npos ? "" : resto.substr(inicio);
}

static void mostrarAjuda() {
    cout << "Comandos do terminal de teste:\n"
         << "  criar <nome>                    cria a conta (pede a senha; a chave sai da senha e nunca vai ao no)\n"
         << "  usuario <nome>                  entra numa conta (pede a senha; teste: passageiro1/2, qualquer senha)\n"
         << "  eu                              saldo e servidor da conta atual\n"
         << "  dar <conta> <valor>             da tokens a uma conta (sai de passageiro1/passageiro2)\n"
         << "  pagar <destino> <valor> [obs]   transferencia da conta atual\n"
         << "  evento <tipo> <destino|-> [obs] registro sem tokens (AVALIACAO, RESERVA...)\n"
         << "  carona <de> <para> <vagas> <preco> <partida> <chegada> [AAAA-MM-DD]   oferece uma carona\n"
         << "                                   (horarios em HHMM; a data e hoje se omitida; fuso do consorcio UTC-3)\n"
         << "  caronas                         caronas oferecidas pela conta atual\n"
         << "  buscar <origem> <destino>       itinerarios disponiveis (conexoes incluidas)\n"
         << "  reservar <id da carona>         reserva uma vaga (os tokens ficam guardados)\n"
         << "  reservar-itinerario <id> <id>.. reserva VARIOS trechos de uma vez (tudo ou nada), na ordem da viagem\n"
         << "  cancelar-itinerario <id>        cancela o itinerario inteiro (I<bloco>-<pos>) e devolve os tokens\n"
         << "  passagens                       reservas da conta atual\n"
         << "  cancelar-reserva <id>           passageiro cancela e recebe os tokens de volta\n"
         << "  cancelar-carona <id>            motorista cancela e devolve os tokens a todos\n"
         << "  concluir <id da carona>         motorista conclui e recebe os tokens guardados\n"
         << "  historico                       transacoes da conta atual\n"
         << "  saldos                          saldo de todas as contas (segundo o no atual)\n"
         << "  cadeia                          blocos do no atual\n"
         << "  status <hash>                   estado de um bloco (PREPARADA/CONFIRMADA)\n"
         << "  nos                             quais nos estao vivos e com que altura\n"
         << "  usar <0-4>                      troca o no que recebe os comandos\n"
         << "  sincronizar                     manda o no atual sincronizar\n"
         << "  adulterar [indice]              corrompe um bloco do no atual (demo)\n"
         << "  ajuda | sair\n";
}

// Deriva a chave da senha e confere com a chave pública que está no ledger. Devolve true se entrou.
static bool fazerLogin(const string &nome, const string &senha, long long &saldo, bool imprimirErro = true) {
    chavesPrivadas[nome] = chavePrivadaDaConta(nome, senha);
    Resposta resposta = chamarNoAtual("GET", "/api/cliente/eu", "", nome);
    if (resposta.alcancouNo && resposta.codigoStatus == 200) {
        json dados = json::parse(resposta.corpo, nullptr, false);
        if (!dados.is_discarded() &&
            dados.value("chavePublica", "") == assinatura::chavePublicaDe(chavesPrivadas[nome])) {
            saldo = dados.value("saldo", 0LL);
            return true;
        }
    }
    chavesPrivadas.erase(nome);
    if (!resposta.alcancouNo || resposta.codigoStatus >= 500) {
        if (imprimirErro) mostrar(resposta);
    } else if (imprimirErro) {
        cout << "Conta ou senha incorretos.\n";
    }
    return false;
}

static void comandoUsuario(istringstream &argumentos) {
    string nome;
    argumentos >> nome;
    if (!nomeContaValido(nome)) {
        cout << "Uso: usuario <nome> (a senha e pedida em seguida)\n";
        return;
    }

    long long saldo = 0;
    string senha = lerSenha();
    if (fazerLogin(nome, senha, saldo)) {
        contaAtual = nome;
        cout << "Conta '" << contaAtual << "' autenticada | saldo " << saldo << "\n";
    }
}

static void comandoCriar(istringstream &argumentos) {
    string nome;
    argumentos >> nome;
    if (!nomeContaValido(nome)) {
        cout << "Uso: criar <nome> (letras, numeros, _ ou -; ate 32 caracteres)\n";
        return;
    }

    string senha = lerSenha("Senha (minimo " + to_string(tamanhoMinimoSenha) + " caracteres): ");
    if (senha != lerSenha("Repita a senha: ")) {
        cout << "As senhas sao diferentes.\n";
        return;
    }

    if (senha.size() < tamanhoMinimoSenha) {
        cout << "A senha precisa ter pelo menos " << tamanhoMinimoSenha << " caracteres.\n";
        return;
    }

    cout << "Preparando a conta..." << endl;
    assinatura::ParDeChaves par = assinatura::parDeChavesDaSenha(nome, senha);
    Transferencia cadastro;
    cadastro.tipo = "CADASTRO";
    cadastro.origem = nome;
    cadastro.detalhe = par.publica;
    assinarTransacao(cadastro, par.privada);   // assinada com a própria chave nova

    json corpoJson = {{"conta", nome}, {"chavePublica", par.publica},
                      {"nonce", cadastro.nonce}, {"assinatura", cadastro.assinatura}};
    Resposta resposta = chamarNoAtual("POST", "/api/cliente/usuarios", corpoJson.dump());
    mostrar(resposta);

    long long saldo = 0;
    if (resposta.alcancouNo && resposta.codigoStatus == 200 && fazerLogin(nome, senha, saldo)) {
        contaAtual = nome;
        cout << "Conta '" << nome << "' criada e autenticada. Nao ha recuperacao de senha.\n";
    }
}

static void comandoEu() {
    if (!exigirConta()) return;
    mostrar(chamarNoAtual("GET", "/api/cliente/eu", "", contaAtual));
}

static void enviarTransacao(const string &conta, const string &tipo, const string &destino,
                            long long valor, const string &detalhe, bool imprimir = true) {
    json corpoJson = {{"tipo", tipo}, {"destino", destino}, {"valor", valor}, {"detalhe", detalhe}};
    mostrar(chamarNoAtual("POST", "/api/cliente/reservas", corpoJson.dump(), conta), imprimir);
}

static void comandoDar(istringstream &argumentos) {
    string destino;
    long long valor = 0;
    argumentos >> destino;
    if (!nomeContaValido(destino) || !lerValor(argumentos, valor) || valor == 0) {
        cout << "Uso: dar <conta> <valor>\n";
        return;
    }

    // Só o gênesis cria tokens (passageiro1 e passageiro2 começam com 1000).
    // Então "dar" é uma transferência normal a partir de uma dessas duas contas.
    for (const string &doador : {string("passageiro1"), string("passageiro2")}) {
        if (doador == destino) continue;

        long long saldoDoDoador = 0;
        if (!chavesPrivadas.count(doador) && !fazerLogin(doador, "", saldoDoDoador, false)) {
            cout << doador << " nao conseguiu entrar neste no\n";
            continue;
        }

        json corpoJson = {{"tipo", "TRANSFERENCIA"}, {"destino", destino}, {"valor", valor}, {"detalhe", "faucet"}};
        Resposta resposta = chamarNoAtual("POST", "/api/cliente/reservas", corpoJson.dump(), doador);

        if (!resposta.alcancouNo) {
            mostrar(resposta);
            return;
        }
        if (resposta.codigoStatus == 200) {
            cout << doador << " -> " << destino << ": " << valor << " tokens (bloco confirmado)\n";
            return;
        }
        cout << doador << " nao conseguiu (HTTP " << resposta.codigoStatus << "): "
             << json::parse(resposta.corpo, nullptr, false).value("erro", "?") << "\n";
    }
    cout << "Nenhum doador conseguiu. Veja 'nos' e 'saldos'.\n";
}

static void comandoPagar(istringstream &argumentos) {
    if (!exigirConta()) return;
    string destino;
    long long valor = 0;
    argumentos >> destino;
    if (!nomeContaValido(destino) || !lerValor(argumentos, valor) || valor == 0) {
        cout << "Uso: pagar <destino> <valor> [obs]\n";
        return;
    }
    enviarTransacao(contaAtual, "TRANSFERENCIA", destino, valor, restoDaLinha(argumentos));
}

static void comandoEvento(istringstream &argumentos) {
    if (!exigirConta()) return;
    string tipo, destino;
    argumentos >> tipo >> destino;
    if (tipo.empty() || destino.empty()) {
        cout << "Uso: evento <tipo> <destino|-> [obs]\n";
        return;
    }
    enviarTransacao(contaAtual, tipo, destino == "-" ? "" : destino, 0, restoDaLinha(argumentos));
}

// "dd/mm" de um instante em segundos Unix, no fuso do consórcio ("" se não houver)
static string formatarDia(long long saida) {
    if (saida <= 0) return "";
    time_t noConsorcio = static_cast<time_t>(saida + fusoDoConsorcioSegundos);
    tm dia;
    gmtime_r(&noConsorcio, &dia);
    char texto[16];
    strftime(texto, sizeof(texto), "%d/%m", &dia);
    return texto;
}

static string resumirCarona(const json &carona) {
    return carona.value("id", "?") + " " + carona.value("de", "?") + " -> " + carona.value("para", "?") +
           " | vagas " + to_string(carona.value("vagasLivres", 0)) + "/" + to_string(carona.value("vagas", 0)) +
           " | preco " + to_string(carona.value("preco", 0LL)) +
           " | " + formatarDia(carona.value("saida", 0LL)) + " " + to_string(carona.value("partida", 0LL)) + "-" + to_string(carona.value("chegada", 0LL)) +
           " | " + carona.value("estado", "?");
}

static string lerIdentificador(istringstream &argumentos) {
    string identificador;
    argumentos >> identificador;
    return identificador;
}

// Instante da partida em segundos Unix: data AAAA-MM-DD (hoje, no fuso do consórcio, se vazia) + HHMM
static bool calcularSaida(long long partida, const string &data, long long &saida) {
    if (partida < 0 || partida / 100 > 23 || partida % 100 > 59) return false;

    time_t agoraNoConsorcio = time(nullptr) + fusoDoConsorcioSegundos;   // relógio de Brasília, lido como UTC
    tm dia;
    gmtime_r(&agoraNoConsorcio, &dia);

    if (!data.empty()) {
        int ano = 0, mes = 0, diaDoMes = 0;
        if (sscanf(data.c_str(), "%d-%d-%d", &ano, &mes, &diaDoMes) != 3 ||
            mes < 1 || mes > 12 || diaDoMes < 1 || diaDoMes > 31) return false;
        dia.tm_year = ano - 1900;
        dia.tm_mon = mes - 1;
        dia.tm_mday = diaDoMes;
    }
    dia.tm_hour = static_cast<int>(partida / 100);
    dia.tm_min = static_cast<int>(partida % 100);
    dia.tm_sec = 0;
    saida = static_cast<long long>(timegm(&dia)) - fusoDoConsorcioSegundos;
    return true;
}

static void comandoCarona(istringstream &argumentos) {
    if (!exigirConta()) return;
    string de, para;
    long long vagas = 0, preco = 0, partida = 0, chegada = 0;
    if (!(argumentos >> de >> para >> vagas >> preco >> partida >> chegada)) {
        cout << "Uso: carona <de> <para> <vagas> <preco> <partida> <chegada> [AAAA-MM-DD]\n"
             << "     horarios em HHMM (ex.: 1430); a data e hoje se for omitida (fuso do consorcio, UTC-3)\n";
        return;
    }
    string data;
    argumentos >> data;

    long long saida = 0;
    if (!calcularSaida(partida, data, saida)) {
        cout << "Data ou horario de partida invalido. Use AAAA-MM-DD e HHMM (ex.: 2030-01-10 e 800)\n";
        return;
    }

    json corpoJson = {{"de", de}, {"para", para}, {"vagas", vagas}, {"preco", preco},
                      {"partida", partida}, {"chegada", chegada}, {"saida", saida}};
    mostrar(chamarNoAtual("POST", "/api/cliente/caronas", corpoJson.dump(), contaAtual));
}

static void comandoCaronas() {
    if (!exigirConta()) return;
    json lista = mostrar(chamarNoAtual("GET", "/api/cliente/caronas", "", contaAtual), false);
    if (!lista.is_array()) return;
    if (lista.empty()) cout << "Nenhuma carona oferecida.\n";
    for (const auto &carona : lista) {
        string passageiros;
        for (const auto &passageiro : carona["passageiros"]) passageiros += " " + passageiro.get<string>();
        cout << resumirCarona(carona) << " | passageiros:" << (passageiros.empty() ? " nenhum" : passageiros) << "\n";
    }
}

static void comandoBuscar(istringstream &argumentos) {
    if (!exigirConta()) return;
    string origem, destino;
    argumentos >> origem >> destino;
    if (origem.empty() || destino.empty()) {
        cout << "Uso: buscar <origem> <destino>\n";
        return;
    }

    json lista = mostrar(chamarNoAtual("GET", "/api/cliente/itinerarios?origem=" + origem + "&destino=" + destino,
                                       "", contaAtual), false);
    if (!lista.is_array()) return;
    if (lista.empty()) cout << "Nenhum itinerario disponivel.\n";

    int numero = 1;
    for (const auto &itinerario : lista) {
        cout << "Opcao " << numero++ << " | preco total " << itinerario.value("precoTotal", 0LL) << "\n";
        string idsDaOpcao;
        for (const auto &trecho : itinerario["trechos"]) {
            cout << "    " << resumirCarona(trecho) << "\n";
            idsDaOpcao += " " + trecho.value("id", "?");
        }
        cout << "    -> reservar-itinerario" << idsDaOpcao << "\n";
    }
}

static void comandoReservar(istringstream &argumentos) {
    if (!exigirConta()) return;
    string idCarona = lerIdentificador(argumentos);
    if (idCarona.empty()) {
        cout << "Uso: reservar <id da carona>\n";
        return;
    }
    enviarTransacao(contaAtual, "RESERVA", idCarona, 0, "");
}

static void comandoReservarItinerario(istringstream &argumentos) {
    if (!exigirConta()) return;
    json caronas = json::array();
    string idCarona;
    while (argumentos >> idCarona) caronas.push_back(idCarona);
    if (caronas.empty()) {
        cout << "Uso: reservar-itinerario <id carona 1> <id carona 2> ... (na ordem da viagem)\n";
        return;
    }
    json corpoJson = {{"caronas", caronas}};
    mostrar(chamarNoAtual("POST", "/api/cliente/itinerarios", corpoJson.dump(), contaAtual));
}

static void comandoPassagens() {
    if (!exigirConta()) return;
    json lista = mostrar(chamarNoAtual("GET", "/api/cliente/passagens", "", contaAtual), false);
    if (!lista.is_array()) return;
    if (lista.empty()) cout << "Nenhuma reserva.\n";
    for (const auto &reserva : lista) {
        cout << reserva.value("id", "?") << " | carona " << reserva.value("carona", "?")
             << " | guardado " << reserva.value("valor", 0LL) << " | " << reserva.value("estado", "?");
        string itinerario = reserva.value("itinerario", "");
        if (!itinerario.empty()) cout << " | itinerario " << itinerario;
        if (reserva.value("retido", 0LL) > 0) cout << " | retido " << reserva.value("retido", 0LL) << " (cancelamento perto da saida)";
        cout << "\n";
    }
}

// Cancelar/concluir: o id vai na URL
static void comandoSobreId(istringstream &argumentos, const string &metodo, const string &caminhoBase,
                           const string &sufixo, const string &uso) {
    if (!exigirConta()) return;
    string identificador = lerIdentificador(argumentos);
    if (identificador.empty()) {
        cout << "Uso: " << uso << "\n";
        return;
    }
    mostrar(chamarNoAtual(metodo, caminhoBase + identificador + sufixo, "", contaAtual));
}

static void comandoHistorico() {
    if (!exigirConta()) return;
    json lista = mostrar(chamarNoAtual("GET", "/api/cliente/reservas", "", contaAtual), false);
    if (!lista.is_array()) return;
    if (lista.empty()) cout << "Sem transacoes.\n";
    for (const auto &item : lista) {
        cout << "bloco " << item.value("bloco", 0) << " | " << resumirTransacao(item)
             << " | id " << item.value("id", "").substr(0, 8) << "\n";
    }
}

static void comandoSaldos() {
    json saldos = mostrar(chamarNoAtual("GET", "/api/consorcio/saldos"), false);
    if (!saldos.is_object()) return;
    for (auto it = saldos.begin(); it != saldos.end(); ++it) {
        cout << "  " << left << setw(20) << it.key() << it.value() << "\n";
    }
}

static void comandoCadeia() {
    json blocos = mostrar(chamarNoAtual("GET", "/api/consorcio/chain"), false);
    if (!blocos.is_array()) return;
    for (const auto &bloco : blocos) {
        string txs;
        for (const auto &tx : bloco["txs"]) txs += (txs.empty() ? "" : " ; ") + resumirTransacao(tx);
        cout << "#" << bloco.value("indice", 0) << " " << bloco.value("hash", "").substr(0, 8)
             << " por " << bloco.value("proponente", "?") << " | " << txs << "\n";
    }
}

static void comandoStatus(istringstream &argumentos) {
    string idBloco;
    argumentos >> idBloco;
    if (idBloco.empty()) {
        cout << "Uso: status <hash completo do bloco>\n";
        return;
    }
    mostrar(chamarNoAtual("GET", "/api/consorcio/reservas/" + idBloco + "/status"));
}

static void comandoNos() {
    for (size_t i = 0; i < nosDisponiveis.size(); i++) {
        Resposta resposta = chamar(static_cast<int>(i), "GET", "/api/consorcio/vivo");
        cout << (static_cast<int>(i) == indiceNoAtual ? "* " : "  ") << i << " "
             << left << setw(22) << (nosDisponiveis[i].host + ":" + to_string(nosDisponiveis[i].porta));

        if (!resposta.alcancouNo) {
            cout << "INACESSIVEL\n";
            continue;
        }
        json corpoJson = json::parse(resposta.corpo, nullptr, false);
        if (corpoJson.is_discarded()) {
            cout << "HTTP " << resposta.codigoStatus << " (corpo ilegivel)\n";
            continue;
        }
        cout << left << setw(16) << corpoJson.value("no", "?")
             << "altura " << corpoJson.value("altura", 0)
             << " | " << (corpoJson.value("valida", false) ? "valida" : "INVALIDA") << "\n";
    }
}

int main(int argc, char **argv) {
    if (argc == 1) {
        for (int i = 0; i < 5; i++) nosDisponiveis.push_back({"127.0.0.1", 8081 + i});
    } else {
        for (int i = 1; i < argc; i++) {
            string endereco = argv[i];
            size_t separador = endereco.rfind(':');
            int porta = separador == string::npos ? 0 : atoi(endereco.substr(separador + 1).c_str());
            if (separador == string::npos || porta <= 0 || porta > 65535) {
                cerr << "Endereco invalido: " << endereco << " (use host:porta)\n";
                return 1;
            }
            nosDisponiveis.push_back({endereco.substr(0, separador), porta});
        }
    }

    cout << "VaiJunto - terminal de teste. No atual: " << nosDisponiveis[0].host << ":"
         << nosDisponiveis[0].porta << ". Digite 'ajuda'.\n";

    string linha;
    while (true) {
        cout << (contaAtual.empty() ? "-" : contaAtual) << "@" << nosDisponiveis[indiceNoAtual].host
             << ":" << nosDisponiveis[indiceNoAtual].porta << "> " << flush;
        if (!getline(cin, linha)) break;

        istringstream argumentos(linha);
        string comando;
        if (!(argumentos >> comando)) continue;

        if (comando == "ajuda") mostrarAjuda();
        else if (comando == "criar") comandoCriar(argumentos);
        else if (comando == "usuario") comandoUsuario(argumentos);
        else if (comando == "eu") comandoEu();
        else if (comando == "dar") comandoDar(argumentos);
        else if (comando == "pagar") comandoPagar(argumentos);
        else if (comando == "evento") comandoEvento(argumentos);
        else if (comando == "carona") comandoCarona(argumentos);
        else if (comando == "caronas") comandoCaronas();
        else if (comando == "buscar") comandoBuscar(argumentos);
        else if (comando == "reservar") comandoReservar(argumentos);
        else if (comando == "reservar-itinerario") comandoReservarItinerario(argumentos);
        else if (comando == "passagens") comandoPassagens();
        else if (comando == "cancelar-reserva")
            comandoSobreId(argumentos, "DELETE", "/api/cliente/reservas/", "", "cancelar-reserva <id da reserva>");
        else if (comando == "cancelar-carona")
            comandoSobreId(argumentos, "DELETE", "/api/cliente/caronas/", "", "cancelar-carona <id da carona>");
        else if (comando == "cancelar-itinerario")
            comandoSobreId(argumentos, "DELETE", "/api/cliente/itinerarios/", "", "cancelar-itinerario <id do itinerario>");
        else if (comando == "concluir")
            comandoSobreId(argumentos, "POST", "/api/cliente/caronas/", "/concluir", "concluir <id da carona>");
        else if (comando == "historico") comandoHistorico();
        else if (comando == "saldos") comandoSaldos();
        else if (comando == "cadeia") comandoCadeia();
        else if (comando == "status") comandoStatus(argumentos);
        else if (comando == "nos") comandoNos();
        else if (comando == "usar") {
            int indice = -1;
            argumentos >> indice;
            if (indice < 0 || indice >= static_cast<int>(nosDisponiveis.size())) {
                cout << "Indice invalido (0 a " << nosDisponiveis.size() - 1 << ")\n";
            } else {
                indiceNoAtual = indice;
            }
        }
        else if (comando == "sincronizar") mostrar(chamarNoAtual("POST", "/api/consorcio/sincronizar"));
        else if (comando == "adulterar") {
            int indice = 1;
            argumentos >> indice;
            mostrar(chamarNoAtual("POST", "/api/consorcio/adulterar?indice=" + to_string(indice)));
        }
        else if (comando == "sair") break;
        else cout << "Comando desconhecido. Digite 'ajuda'.\n";
    }
    return 0;
}
