// Stub SÓ para o teste das regras do ledger: não faz criptografia (assinatura "ok" é aceita).
#include <cctype>
#include "assinatura.hpp"
#include "sha256.hpp"

namespace assinatura {
bool ehHex(const string &t, size_t n) {
    if (t.size() != n) return false;
    for (char c : t) if (!isxdigit(static_cast<unsigned char>(c))) return false;
    return true;
}
ParDeChaves parDeChavesDaSemente(const string &semente) { string h = sha256Hex(semente); return {h, h + h}; }
bool verificar(const string &, const string &, const string &assinaturaHex) { return assinaturaHex == "ok"; }
}
string mensagemDaTransacao(const Transferencia &) { return ""; }
void assinarTransacao(Transferencia &tx, const string &) { if (tx.nonce == 0) tx.nonce = 1; tx.assinatura = "ok"; }
