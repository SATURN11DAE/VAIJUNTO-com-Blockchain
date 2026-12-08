#pragma once

#include <string>
#include <vector>

#include "json.hpp"
#include "util.hpp"

using json = nlohmann::json;

// Conversão entre os tipos do ledger e JSON
json blocoParaJson(const Bloco &bloco);
Bloco jsonParaBloco(const json &j);
json caronaParaJson(const Carona &carona);
json reservaParaJson(const Reserva &reserva);
json cadeiaParaJson(const std::vector<Bloco> &cadeia);
std::vector<Bloco> jsonParaCadeia(const std::string &texto);

// Persistência em disco
void salvarLedger();
void carregarLedger();

// Identidade criptográfica dos nós do consórcio.
// A chave privada vem de VAIJUNTO_NO_PRIVADA; as cinco públicas, de config/chaves_nos.json.
bool configurarAutenticacaoNos(std::string &erro);
bool verificarAutenticacaoNo(const std::string &metodo, const std::string &caminho,
                             const std::string &corpo, const std::string &idNo,
                             const std::string &timestamp, const std::string &nonce,
                             const std::string &assinatura, std::string &erro);
std::string assinarRespostaNo(const std::string &metodo, const std::string &caminho,
                              const std::string &idNo, const std::string &timestamp,
                              const std::string &noncePedido, int status, const std::string &corpo);
bool verificarRespostaNo(const std::string &metodo, const std::string &caminho,
                         const std::string &idNoEsperado, const std::string &timestamp,
                         const std::string &noncePedido, int status, const std::string &corpo,
                         const std::string &assinatura, std::string &erro);

// Cliente HTTP para falar com os outros nós.
// Esconde a biblioteca httplib: quem usa só vê "alcancouNo / codigoStatus / corpo".
// Toda requisição leva o cabeçalho X-Server-Id (quem está falando).
struct RespostaHttp {
    bool alcancouNo = false;  // false = nó inacessível (recusou conexão ou estourou timeout)
    int codigoStatus = 0;
    std::string corpo;
};

RespostaHttp httpGet(const NoDaRede &no, const std::string &caminho);
RespostaHttp httpPost(const NoDaRede &no, const std::string &caminho, const std::string &corpo);
RespostaHttp httpPut(const NoDaRede &no, const std::string &caminho, const std::string &corpo = "");
RespostaHttp httpDelete(const NoDaRede &no, const std::string &caminho);
