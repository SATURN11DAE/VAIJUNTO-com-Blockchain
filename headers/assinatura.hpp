#pragma once

#include <string>

#include "util.hpp"

using namespace std;

// ASSINATURA DIGITAL (Ed25519, via TweetNaCl em bibliotecas/tweetnacl.c)
//
// Cada usuário tem um par de chaves:
//   - chave PRIVADA (64 bytes = 128 caracteres hex): fica só com o usuário e assina as transações
//   - chave PÚBLICA (32 bytes =  64 caracteres hex): vai para o ledger (transação CADASTRO)
//     e é com ela que TODOS os nós conferem se a transação é mesmo do dono da conta.
// Assinaturas têm 64 bytes (128 caracteres hex).

namespace assinatura {
    struct ParDeChaves {
        string publica;
        string privada;
    };

    // true se 'texto' tem exatamente 'tamanho' caracteres hexadecimais
    bool ehHex(const string &texto, size_t tamanho);

    // Par novo, sorteado em /dev/urandom
    ParDeChaves gerarParDeChaves();

    // Par determinístico a partir de uma semente (só para as contas de teste do gênesis)
    ParDeChaves parDeChavesDaSemente(const string &semente);

    // Par derivado de conta + senha. IGUAL ao do navegador (clienteWeb.hpp, parDeChavesDaSenha):
    // SHA-512 de "vaijunto-v1:<conta>:<senha>", repetido 30000 vezes; os 32 primeiros bytes são a semente.
    ParDeChaves parDeChavesDaSenha(const string &conta, const string &senha);

    // Chave pública correspondente a uma privada ("" se a privada for inválida)
    string chavePublicaDe(const string &privadaHex);

    string assinar(const string &privadaHex, const string &mensagem);
    bool verificar(const string &publicaHex, const string &mensagem, const string &assinaturaHex);

    // Número aleatório (< 2^53, cabe em um double do JavaScript) para o campo 'nonce'
    long long nonceAleatorio();
}

// Texto exato que o usuário assina em uma transação. Cada campo entra com seu tamanho
// ("4:ab12;"), então dois conteúdos diferentes nunca viram o mesmo texto.
string mensagemDaTransacao(const Transferencia &tx);

// Preenche 'nonce' (se 0) e 'assinatura' da transação
void assinarTransacao(Transferencia &tx, const string &privadaHex);

// Texto assinado em requisições de LEITURA (GET), para provar quem está perguntando
string mensagemDaRequisicao(const string &metodo, const string &alvo, long long timestamp, const string &conta);
