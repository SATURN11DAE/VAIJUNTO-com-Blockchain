#include "assinatura.hpp"

#include <cstdio>
#include <cstring>
#include <mutex>
#include <random>
#include <sstream>
#include <unordered_set>

#include "sha256.hpp"

extern "C" {
#include "tweetnacl.h"
}

using namespace std;

// O TweetNaCl pede esta função para sortear chaves. Com 'sementeFixa' definida (só dentro de
// parDeChavesDaSemente), ela devolve a semente em vez de bytes aleatórios.
static thread_local const unsigned char *sementeFixa = nullptr;

extern "C" void randombytes(unsigned char *destino, unsigned long long tamanho) {
    if (sementeFixa != nullptr) {
        memcpy(destino, sementeFixa, tamanho);
        return;
    }

    FILE *arquivo = fopen("/dev/urandom", "rb");
    size_t lidos = arquivo ? fread(destino, 1, tamanho, arquivo) : 0;
    if (arquivo) fclose(arquivo);
    if (lidos != tamanho) {
        // Sem /dev/urandom: cai para o gerador do C++ (não deveria acontecer em Linux)
        random_device sorteio;
        for (unsigned long long i = 0; i < tamanho; i++) destino[i] = static_cast<unsigned char>(sorteio());
    }
}

namespace assinatura {

static string paraHex(const unsigned char *bytes, size_t tamanho) {
    static const char digitos[] = "0123456789abcdef";
    string texto;
    for (size_t i = 0; i < tamanho; i++) {
        texto.push_back(digitos[bytes[i] >> 4]);
        texto.push_back(digitos[bytes[i] & 0x0F]);
    }
    return texto;
}

static int valorDoDigito(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool ehHex(const string &texto, size_t tamanho) {
    if (texto.size() != tamanho) return false;
    for (char c : texto) {
        if (valorDoDigito(c) < 0) return false;
    }
    return true;
}

static vector<unsigned char> deHex(const string &texto) {
    vector<unsigned char> bytes;
    for (size_t i = 0; i + 1 < texto.size(); i += 2) {
        bytes.push_back(static_cast<unsigned char>(valorDoDigito(texto[i]) * 16 + valorDoDigito(texto[i + 1])));
    }
    return bytes;
}

ParDeChaves gerarParDeChaves() {
    unsigned char publica[crypto_sign_PUBLICKEYBYTES];
    unsigned char privada[crypto_sign_SECRETKEYBYTES];
    crypto_sign_keypair(publica, privada);
    return {paraHex(publica, sizeof(publica)), paraHex(privada, sizeof(privada))};
}

ParDeChaves parDeChavesDaSemente(const string &semente) {
    // A semente de 32 bytes é o SHA-256 do texto informado
    vector<unsigned char> hash = deHex(sha256Hex(semente));

    unsigned char publica[crypto_sign_PUBLICKEYBYTES];
    unsigned char privada[crypto_sign_SECRETKEYBYTES];
    sementeFixa = hash.data();
    crypto_sign_keypair(publica, privada);
    sementeFixa = nullptr;
    return {paraHex(publica, sizeof(publica)), paraHex(privada, sizeof(privada))};
}

ParDeChaves parDeChavesDaSenha(const string &conta, const string &senha) {
    constexpr int iteracoes = 30000;   // tem de ser igual a ITERACOES_DA_SENHA do clienteWeb.hpp
    string entrada = "vaijunto-v1:" + conta + ":" + senha;
    unsigned char h[64];
    crypto_hash(h, reinterpret_cast<const unsigned char *>(entrada.data()), entrada.size());
    for (int i = 0; i < iteracoes; i++) {
        unsigned char proximo[64];
        crypto_hash(proximo, h, sizeof(h));
        memcpy(h, proximo, sizeof(h));
    }

    unsigned char publica[crypto_sign_PUBLICKEYBYTES];
    unsigned char privada[crypto_sign_SECRETKEYBYTES];
    sementeFixa = h;   // os 32 primeiros bytes viram a semente
    crypto_sign_keypair(publica, privada);
    sementeFixa = nullptr;
    return {paraHex(publica, sizeof(publica)), paraHex(privada, sizeof(privada))};
}

string chavePublicaDe(const string &privadaHex) {
    // No formato do NaCl, a chave privada de 64 bytes termina com a pública (32 bytes)
    if (!ehHex(privadaHex, 2 * crypto_sign_SECRETKEYBYTES)) return "";
    return privadaHex.substr(64);
}

string assinar(const string &privadaHex, const string &mensagem) {
    if (!ehHex(privadaHex, 2 * crypto_sign_SECRETKEYBYTES)) return "";
    vector<unsigned char> privada = deHex(privadaHex);

    vector<unsigned char> assinada(mensagem.size() + crypto_sign_BYTES);
    unsigned long long tamanhoAssinada = 0;
    crypto_sign(assinada.data(), &tamanhoAssinada,
                reinterpret_cast<const unsigned char *>(mensagem.data()), mensagem.size(), privada.data());

    // O resultado é "assinatura (64 bytes) + mensagem": guardamos só a assinatura
    return paraHex(assinada.data(), crypto_sign_BYTES);
}

// Conferir uma assinatura custa alguns milissegundos e a cadeia inteira é revalidada a cada
// requisição. Então lembramos das assinaturas que já foram conferidas e estavam certas.
static unordered_set<string> assinaturasConferidas;
static mutex mutexAssinaturasConferidas;

bool verificar(const string &publicaHex, const string &mensagem, const string &assinaturaHex) {
    if (!ehHex(publicaHex, 2 * crypto_sign_PUBLICKEYBYTES) || !ehHex(assinaturaHex, 2 * crypto_sign_BYTES)) {
        return false;
    }

    string chaveDoCache = publicaHex + assinaturaHex + sha256Hex(mensagem);
    {
        lock_guard<mutex> trava(mutexAssinaturasConferidas);
        if (assinaturasConferidas.count(chaveDoCache)) return true;
    }

    vector<unsigned char> publica = deHex(publicaHex);
    vector<unsigned char> assinada = deHex(assinaturaHex);
    assinada.insert(assinada.end(), mensagem.begin(), mensagem.end());

    vector<unsigned char> recuperada(assinada.size());
    unsigned long long tamanhoRecuperado = 0;
    bool valida = crypto_sign_open(recuperada.data(), &tamanhoRecuperado, assinada.data(),
                                   assinada.size(), publica.data()) == 0;

    if (valida) {
        lock_guard<mutex> trava(mutexAssinaturasConferidas);
        assinaturasConferidas.insert(chaveDoCache);
    }
    return valida;
}

long long nonceAleatorio() {
    random_device sorteio;
    mt19937_64 gerador((static_cast<unsigned long long>(sorteio()) << 32) ^ sorteio());
    return static_cast<long long>(gerador() % (1ULL << 52)) + 1;
}

}  // namespace assinatura

static void acrescentarCampo(ostringstream &saida, const string &valor) {
    saida << valor.size() << ':' << valor << ';';
}

string mensagemDaTransacao(const Transferencia &tx) {
    ostringstream saida;
    saida << "vaijunto-tx-v1;";
    acrescentarCampo(saida, tx.tipo);
    acrescentarCampo(saida, tx.origem);
    acrescentarCampo(saida, tx.destino);
    acrescentarCampo(saida, to_string(tx.valor));
    acrescentarCampo(saida, tx.detalhe);
    acrescentarCampo(saida, to_string(tx.nonce));
    return saida.str();
}

void assinarTransacao(Transferencia &tx, const string &privadaHex) {
    if (tx.nonce == 0) tx.nonce = assinatura::nonceAleatorio();
    tx.assinatura = assinatura::assinar(privadaHex, mensagemDaTransacao(tx));
}

string mensagemDaRequisicao(const string &metodo, const string &alvo, long long timestamp, const string &conta) {
    ostringstream saida;
    saida << "vaijunto-req-v1;";
    acrescentarCampo(saida, metodo);
    acrescentarCampo(saida, alvo);
    acrescentarCampo(saida, to_string(timestamp));
    acrescentarCampo(saida, conta);
    return saida.str();
}
