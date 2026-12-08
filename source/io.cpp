#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <ctime>
#include <mutex>
#include <unordered_map>
#include <cstdlib>
#include <stdexcept>

#include "assinatura.hpp"
#include "sha256.hpp"

#include "httplib.h"
#include "io.hpp"

using namespace std;

// JSON <-> LEDGER
json blocoParaJson(const Bloco &bloco) {
    json txsJson = json::array();
    for (const auto &tx : bloco.txs) {
        txsJson.push_back({
            {"tipo", tx.tipo},
            {"origem", tx.origem},
            {"destino", tx.destino},
            {"valor", tx.valor},
            {"detalhe", tx.detalhe},
            {"nonce", tx.nonce},
            {"assinatura", tx.assinatura}
        });
    }

    return {
        {"indice", bloco.indice},
        {"timestamp", bloco.timestamp},
        {"hashAnterior", bloco.hashAnterior},
        {"proponente", bloco.proponente},
        {"txs", txsJson},
        {"hash", bloco.hash}
    };
}

json caronaParaJson(const Carona &carona) {
    return {
        {"id", carona.id},
        {"motorista", carona.motorista},
        {"de", carona.de},
        {"para", carona.para},
        {"vagas", carona.vagas},
        {"vagasLivres", carona.vagasLivres},
        {"preco", carona.preco},
        {"partida", carona.partida},
        {"chegada", carona.chegada},
        {"saida", carona.saida},
        {"canceladaTardiamente", carona.canceladaTardiamente},
        {"estado", carona.estado}
    };
}

json reservaParaJson(const Reserva &reserva) {
    return {
        {"id", reserva.id},
        {"carona", reserva.carona},
        {"passageiro", reserva.passageiro},
        {"itinerario", reserva.itinerario},
        {"valor", reserva.valor},
        {"retido", reserva.retido},
        {"tardio", reserva.tardio},
        {"estado", reserva.estado}
    };
}

Bloco jsonParaBloco(const json &j) {
    Bloco bloco;
    bloco.indice = j.at("indice").get<int>();
    bloco.timestamp = j.at("timestamp").get<long long>();
    bloco.hashAnterior = j.at("hashAnterior").get<string>();
    bloco.proponente = j.at("proponente").get<string>();

    for (const auto &txJson : j.at("txs")) {
        Transferencia tx;
        tx.tipo = txJson.value("tipo", "TRANSFERENCIA");
        tx.origem = txJson.at("origem").get<string>();
        tx.destino = txJson.at("destino").get<string>();
        tx.valor = txJson.at("valor").get<long long>();
        tx.detalhe = txJson.value("detalhe", "");
        tx.nonce = txJson.value("nonce", 0LL);
        tx.assinatura = txJson.value("assinatura", "");
        bloco.txs.push_back(tx);
    }

    bloco.hash = j.at("hash").get<string>();
    return bloco;
}

json cadeiaParaJson(const vector<Bloco> &cadeiaOrigem) {
    json blocosJson = json::array();
    for (const auto &bloco : cadeiaOrigem) {
        blocosJson.push_back(blocoParaJson(bloco));
    }
    return blocosJson;
}

vector<Bloco> jsonParaCadeia(const string &texto) {
    vector<Bloco> novaCadeia;
    json blocosJson = json::parse(texto);

    for (const auto &blocoJson : blocosJson) {
        novaCadeia.push_back(jsonParaBloco(blocoJson));
    }
    return novaCadeia;
}

// PERSISTÊNCIA EM ledgers/ledger_<id>.json
// Grava num arquivo temporário e só então troca pelo definitivo (rename é atômico no mesmo diretório):
// uma queda no meio da escrita nunca deixa o ledger pela metade.
void salvarLedger() {
    const string temporario = caminhoLedger + ".tmp";
    {
        ofstream arquivoSaida(temporario, ios::trunc);
        arquivoSaida << cadeiaParaJson(cadeia).dump(2);
        arquivoSaida.flush();
        if (!arquivoSaida) {
            logar("ERRO ao gravar o ledger em " + temporario + ": o arquivo antigo foi mantido");
            return;
        }
    }

    error_code erroRenomear;
    filesystem::rename(temporario, caminhoLedger, erroRenomear);
    if (erroRenomear) {
        logar("ERRO ao trocar o ledger: " + erroRenomear.message());
    }
}

void carregarLedger() {
    cadeia.clear();

    try {
        ifstream arquivoEntrada(caminhoLedger);
        if (arquivoEntrada) {
            stringstream conteudo;
            conteudo << arquivoEntrada.rdbuf();
            cadeia = jsonParaCadeia(conteudo.str());
        }
    } catch (...) {
        cadeia.clear();
    }

    Saldos saldos;
    string erro;

    if (cadeia.empty() || !cadeiaValida(cadeia, saldos, erro)) {
        if (!cadeia.empty()) {
            logar("Arquivo do LEDGER inválido (" + erro + "): recomeçando do gênesis");
        } else {
            logar("Nenhum LEDGER encontrado: criando bloco gênesis");
        }
        cadeia = {criarBlocoGenesis()};
        salvarLedger();
    } else {
        logar("LEDGER carregado do disco: " + to_string(cadeia.size()) + " blocos");
    }
}

// AUTENTICACAO CRIPTOGRAFICA ENTRE NOS
static string chavePrivadaDoNo;
static vector<string> chavesPublicasDosNos;
static mutex mutexNoncesNos;
static unordered_map<string, long long> noncesRecebidos;

static void acrescentarCampoPeer(ostringstream &saida, const string &valor) {
    saida << valor.size() << ':' << valor << ';';
}

static string mensagemPeer(const string &metodo, const string &caminho, const string &idNo,
                           const string &timestamp, const string &nonce, const string &corpo) {
    ostringstream saida;
    saida << "vaijunto-peer-v1;";
    acrescentarCampoPeer(saida, metodo);
    acrescentarCampoPeer(saida, caminho);
    acrescentarCampoPeer(saida, idNo);
    acrescentarCampoPeer(saida, timestamp);
    acrescentarCampoPeer(saida, nonce);
    acrescentarCampoPeer(saida, sha256Hex(corpo));
    return saida.str();
}

bool configurarAutenticacaoNos(string &erro) {
    const char *privadaEnv = getenv("VAIJUNTO_NO_PRIVADA");
    if (!privadaEnv || !assinatura::ehHex(privadaEnv, 128)) {
        erro = "defina VAIJUNTO_NO_PRIVADA com a chave privada Ed25519 deste no (128 caracteres hex)";
        return false;
    }

    const char *arquivoEnv = getenv("VAIJUNTO_CHAVES_PUBLICAS");
    string caminho = arquivoEnv && *arquivoEnv ? arquivoEnv : "config/chaves_nos.json";

    try {
        ifstream arquivo(caminho);
        if (!arquivo) {
            erro = "nao foi possivel abrir " + caminho + " (arquivo com as cinco chaves publicas)";
            return false;
        }
        json configuracao;
        arquivo >> configuracao;

        vector<string> chaves(numeroServidores);
        for (int id = 0; id < numeroServidores; id++) {
            string chave = configuracao.at(to_string(id)).get<string>();
            if (!assinatura::ehHex(chave, 64)) {
                erro = "chave publica invalida para o no " + to_string(id);
                return false;
            }
            chaves[id] = chave;
        }

        string publicaDerivada = assinatura::chavePublicaDe(privadaEnv);
        if (publicaDerivada.empty() || publicaDerivada != chaves[meuId]) {
            erro = "a chave privada configurada nao corresponde a chave publica do no " + to_string(meuId);
            return false;
        }

        chavePrivadaDoNo = privadaEnv;
        chavesPublicasDosNos = std::move(chaves);
        return true;
    } catch (const exception &excecao) {
        erro = string("configuracao de chaves dos nos invalida: ") + excecao.what();
        return false;
    }
}

bool verificarAutenticacaoNo(const string &metodo, const string &caminho, const string &corpo,
                             const string &idNo, const string &timestamp, const string &nonce,
                             const string &assinaturaHex, string &erro) {
    if (idNo.empty() || idNo.size() > 1 || idNo[0] < '0' || idNo[0] > '4') {
        erro = "identidade do no invalida";
        return false;
    }
    int id = idNo[0] - '0';
    if (chavesPublicasDosNos.size() != numeroServidores) {
        erro = "chaves publicas dos nos nao carregadas";
        return false;
    }

    long long instante = 0, numero = 0;
    try {
        size_t fimTimestamp = 0, fimNonce = 0;
        instante = stoll(timestamp, &fimTimestamp);
        numero = stoll(nonce, &fimNonce);
        if (fimTimestamp != timestamp.size() || fimNonce != nonce.size() || numero <= 0) throw invalid_argument("numero");
    } catch (...) {
        erro = "timestamp ou nonce invalido";
        return false;
    }

    const long long agora = static_cast<long long>(time(nullptr));
    if (instante < agora - 30 || instante > agora + 30) {
        erro = "requisicao fora da janela de 30 segundos";
        return false;
    }

    const string mensagem = mensagemPeer(metodo, caminho, idNo, timestamp, nonce, corpo);
    if (!assinatura::verificar(chavesPublicasDosNos[id], mensagem, assinaturaHex)) {
        erro = "assinatura do no invalida";
        return false;
    }

    // O nonce so e consumido depois da assinatura ser validada. A chave inclui o id:
    // cada no possui seu proprio espaco de nonces.
    const string chaveNonce = idNo + ":" + nonce;
    {
        lock_guard<mutex> trava(mutexNoncesNos);
        for (auto it = noncesRecebidos.begin(); it != noncesRecebidos.end();) {
            if (it->second < agora - 60) it = noncesRecebidos.erase(it);
            else ++it;
        }
        if (noncesRecebidos.count(chaveNonce)) {
            erro = "nonce ja utilizado (replay detectado)";
            return false;
        }
        noncesRecebidos[chaveNonce] = instante;
    }
    return true;
}

string assinarRespostaNo(const string &metodo, const string &caminho, const string &idNo,
                         const string &timestamp, const string &noncePedido, int status,
                         const string &corpo) {
    ostringstream mensagem;
    mensagem << "vaijunto-peer-response-v1;";
    acrescentarCampoPeer(mensagem, metodo);
    acrescentarCampoPeer(mensagem, caminho);
    acrescentarCampoPeer(mensagem, idNo);
    acrescentarCampoPeer(mensagem, timestamp);
    acrescentarCampoPeer(mensagem, noncePedido);
    acrescentarCampoPeer(mensagem, to_string(status));
    acrescentarCampoPeer(mensagem, sha256Hex(corpo));
    return assinatura::assinar(chavePrivadaDoNo, mensagem.str());
}

bool verificarRespostaNo(const string &metodo, const string &caminho, const string &idNoEsperado,
                         const string &timestamp, const string &noncePedido, int status,
                         const string &corpo, const string &assinaturaHex, string &erro) {
    if (idNoEsperado.empty() || idNoEsperado.size() != 1 ||
        idNoEsperado[0] < '0' || idNoEsperado[0] > '4') {
        erro = "no de destino desconhecido";
        return false;
    }
    long long instante = 0;
    try {
        size_t fim = 0;
        instante = stoll(timestamp, &fim);
        if (fim != timestamp.size()) throw invalid_argument("timestamp");
    } catch (...) {
        erro = "timestamp da resposta invalido";
        return false;
    }
    const long long agora = static_cast<long long>(time(nullptr));
    if (instante < agora - 30 || instante > agora + 30) {
        erro = "resposta fora da janela de 30 segundos";
        return false;
    }

    ostringstream mensagem;
    mensagem << "vaijunto-peer-response-v1;";
    acrescentarCampoPeer(mensagem, metodo);
    acrescentarCampoPeer(mensagem, caminho);
    acrescentarCampoPeer(mensagem, idNoEsperado);
    acrescentarCampoPeer(mensagem, timestamp);
    acrescentarCampoPeer(mensagem, noncePedido);
    acrescentarCampoPeer(mensagem, to_string(status));
    acrescentarCampoPeer(mensagem, sha256Hex(corpo));

    int id = idNoEsperado[0] - '0';
    if (chavesPublicasDosNos.size() != numeroServidores ||
        !assinatura::verificar(chavesPublicasDosNos[id], mensagem.str(), assinaturaHex)) {
        erro = "assinatura da resposta do no invalida";
        return false;
    }
    return true;
}

// CLIENTE HTTP
// O timeout e o detector de falhas: no que nao responde e tratado como caido.
static unique_ptr<httplib::Client> criarClienteHttp(const NoDaRede &no) {
    auto cliente = make_unique<httplib::Client>(no.host, no.porta);

    cliente->set_connection_timeout(1, 0);
    cliente->set_read_timeout(2, 0);
    cliente->set_write_timeout(2, 0);

    return cliente;
}

static string normalizarCaminho(const string &caminho) {
    if (!caminho.empty() && caminho.front() == '/') return caminho;
    return "/" + caminho;
}

static httplib::Headers montarCabecalhos(const string &metodo, const string &caminho, const string &corpo) {
    const string idNo = to_string(meuId);
    const string timestamp = to_string(static_cast<long long>(time(nullptr)));
    const string nonce = to_string(assinatura::nonceAleatorio());
    const string assinaturaHex = assinatura::assinar(
        chavePrivadaDoNo, mensagemPeer(metodo, caminho, idNo, timestamp, nonce, corpo));

    return {
        {"X-Server-Id", idNo},
        {"X-Server-Timestamp", timestamp},
        {"X-Server-Nonce", nonce},
        {"X-Server-Signature", assinaturaHex}
    };
}

static int idDoNo(const NoDaRede &no) {
    for (int id = 0; id < numeroServidores; id++) if (nomesServidores[id] == no.nome) return id;
    return -1;
}

static RespostaHttp converterResposta(const httplib::Result &resultado, const NoDaRede &no,
                                      const string &metodo, const string &alvo, const string &nonce) {
    if (!resultado) return {};
    int id = idDoNo(no);
    string erro;
    if (id < 0 ||
        resultado->get_header_value("X-Server-Id") != to_string(id) ||
        !verificarRespostaNo(metodo, alvo, to_string(id),
                             resultado->get_header_value("X-Server-Response-Timestamp"),
                             nonce, resultado->status, resultado->body,
                             resultado->get_header_value("X-Server-Response-Signature"), erro)) {
        logar("Resposta nao autenticada de " + no.nome + ": " + (erro.empty() ? "identidade divergente" : erro));
        return {true, 502, "{\"erro\":\"resposta do no nao autenticada\"}"};
    }
    return {true, resultado->status, resultado->body};
}

RespostaHttp httpGet(const NoDaRede &no, const string &caminho) {
    string alvo = normalizarCaminho(caminho);
    auto cabecalhos = montarCabecalhos("GET", alvo, "");
    string nonce = cabecalhos.find("X-Server-Nonce")->second;
    return converterResposta(criarClienteHttp(no)->Get(alvo, cabecalhos), no, "GET", alvo, nonce);
}

RespostaHttp httpPost(const NoDaRede &no, const string &caminho, const string &corpo) {
    string alvo = normalizarCaminho(caminho);
    auto cabecalhos = montarCabecalhos("POST", alvo, corpo);
    string nonce = cabecalhos.find("X-Server-Nonce")->second;
    return converterResposta(criarClienteHttp(no)->Post(alvo, cabecalhos, corpo, "application/json"), no, "POST", alvo, nonce);
}

RespostaHttp httpPut(const NoDaRede &no, const string &caminho, const string &corpo) {
    string alvo = normalizarCaminho(caminho);
    auto cabecalhos = montarCabecalhos("PUT", alvo, corpo);
    string nonce = cabecalhos.find("X-Server-Nonce")->second;
    return converterResposta(criarClienteHttp(no)->Put(alvo, cabecalhos, corpo, "application/json"), no, "PUT", alvo, nonce);
}

RespostaHttp httpDelete(const NoDaRede &no, const string &caminho) {
    string alvo = normalizarCaminho(caminho);
    auto cabecalhos = montarCabecalhos("DELETE", alvo, "");
    string nonce = cabecalhos.find("X-Server-Nonce")->second;
    return converterResposta(criarClienteHttp(no)->Delete(alvo, cabecalhos), no, "DELETE", alvo, nonce);
}
