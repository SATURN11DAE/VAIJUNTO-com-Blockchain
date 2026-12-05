#pragma once

#include <map>
#include <string>
#include <vector>

#include "util.hpp"

using namespace std;

// ESCOLHA DA CADEIA NA SINCRONIZAÇÃO (por apoio dos vizinhos)
//
// Regra antiga: "adota a cadeia mais longa que for válida". Era fraca por dois motivos:
//   1) um nó malicioso podia esticar uma cadeia própria (as contas de teste têm chave pública, então
//      qualquer um assina transações delas) e fazer os outros trocarem de histórico;
//   2) um nó que apagasse uma transação e recalculasse os hashes ficava com uma cadeia válida do mesmo
//      tamanho, e nunca era corrigido.
//
// Regra nova: bloco a bloco, a partir do gênesis, vale a versão que tem mais nós por trás.
// Como o hash de cada bloco inclui o hash do anterior, "ter o bloco X" significa ter todo o histórico
// até ele, então a contagem funciona mesmo com nós atrasados.
//
//   - Bloco que eu NÃO tenho (extensão): só entra se, contando comigo, houver quórum.
//     Ou seja, pelo menos 'apoioMinimoParaAdotar' vizinhos precisam tê-lo.
//   - Bloco que eu tenho, mas os vizinhos têm outro no mesmo lugar (divergência): eu só troco se os
//     vizinhos que defendem o outro bloco forem MAIS do que eu e os vizinhos que concordam comigo.
//   - Empate ou dúvida: fico com o que tenho. Nunca troco blocos confirmados sem maioria.
constexpr int apoioMinimoParaAdotar = quorumMinimo - 1;

struct EscolhaDeCadeia {
    vector<Bloco> cadeia;           // a cadeia que este nó deveria ter
    bool mudou = false;             // true se for diferente da que o nó tem hoje
    size_t primeiroBlocoDiferente = 0;
};

// Função pura (sem rede, sem mutex): recebe a minha cadeia e as cadeias VÁLIDAS dos vizinhos.
// 'genesis' é o bloco 0 esperado. Se a minha cadeia for inválida ('minhaValida' = false), ela é
// ignorada e a escolha recomeça do gênesis, só com o que os vizinhos sustentam.
inline EscolhaDeCadeia escolherCadeiaPorApoio(const Bloco &genesis, const vector<Bloco> &minha, bool minhaValida,
                                              const vector<vector<Bloco>> &dosVizinhos) {
    vector<Bloco> escolhida = {genesis};

    for (size_t i = 1;; i++) {
        const string hashAnterior = escolhida.back().hash;

        // Meu bloco nesta posição, se eu ainda estiver no mesmo caminho que a escolha até aqui
        const Bloco *meu = nullptr;
        if (minhaValida && i < minha.size() && minha[i].hashAnterior == hashAnterior) meu = &minha[i];

        // Quantos vizinhos têm cada bloco possível nesta posição (no mesmo caminho)
        map<string, int> apoio;
        map<string, const Bloco *> blocoDoHash;
        for (const auto &cadeiaDoVizinho : dosVizinhos) {
            if (i >= cadeiaDoVizinho.size() || cadeiaDoVizinho[i].hashAnterior != hashAnterior) continue;
            apoio[cadeiaDoVizinho[i].hash]++;
            blocoDoHash[cadeiaDoVizinho[i].hash] = &cadeiaDoVizinho[i];
        }
        if (meu == nullptr && apoio.empty()) break;

        // Melhor alternativa ao meu bloco. Se duas alternativas empatam, não há vencedora.
        const Bloco *alternativa = nullptr;
        int apoioDaAlternativa = 0;
        bool empate = false;
        for (const auto &[hash, votos] : apoio) {
            if (meu != nullptr && hash == meu->hash) continue;
            if (votos > apoioDaAlternativa) {
                apoioDaAlternativa = votos;
                alternativa = blocoDoHash[hash];
                empate = false;
            } else if (votos == apoioDaAlternativa) {
                empate = true;
            }
        }
        if (empate) alternativa = nullptr;

        const Bloco *escolhido = nullptr;
        if (meu != nullptr) {
            // Eu conto 1 (o meu voto) mais os vizinhos que concordam comigo
            int apoioAoMeu = 1 + (apoio.count(meu->hash) ? apoio[meu->hash] : 0);
            escolhido = (alternativa != nullptr && apoioDaAlternativa > apoioAoMeu) ? alternativa : meu;
        } else if (alternativa != nullptr && apoioDaAlternativa >= apoioMinimoParaAdotar) {
            escolhido = alternativa;
        }
        if (escolhido == nullptr) break;

        escolhida.push_back(*escolhido);
    }

    EscolhaDeCadeia resultado;
    resultado.cadeia = std::move(escolhida);

    if (!minhaValida) {
        resultado.mudou = true;
        resultado.primeiroBlocoDiferente = 1;
        return resultado;
    }

    // Primeiro bloco em que a escolha difere da minha cadeia
    size_t comum = min(resultado.cadeia.size(), minha.size());
    size_t i = 0;
    while (i < comum && resultado.cadeia[i].hash == minha[i].hash) i++;
    resultado.primeiroBlocoDiferente = i;
    resultado.mudou = !(i == comum && resultado.cadeia.size() == minha.size());
    return resultado;
}
