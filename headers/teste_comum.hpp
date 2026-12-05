// Peças comuns dos testes das regras do ledger (assinaturas simuladas: a assinatura "ok" é aceita).
#pragma once
#include <ctime>
#include <iostream>
#include "util.hpp"

static int falhas = 0;
static long long proximoNonce = 100;

static void conferir(const string &nome, bool ok, const string &detalhe = "") {
    cout << (ok ? "[ok]    " : "[FALHA] ") << nome << (ok || detalhe.empty() ? "" : "  -> " + detalhe) << "\n";
    if (!ok) falhas++;
}

static Transferencia tx(const string &tipo, const string &origem, const string &destino, const string &detalhe) {
    Transferencia t;
    t.tipo = tipo; t.origem = origem; t.destino = destino; t.detalhe = detalhe;
    t.nonce = proximoNonce++; t.assinatura = "ok";
    return t;
}

// Instante (segundos Unix) do dia 'dia' de janeiro de 2030, às 'hhmm', no fuso do consórcio
static long long instante(int dia, int hhmm) {
    tm t{};
    t.tm_year = 130; t.tm_mon = 0; t.tm_mday = dia;
    t.tm_hour = hhmm / 100; t.tm_min = hhmm % 100;
    return static_cast<long long>(timegm(&t)) - fusoDoConsorcioSegundos;
}

static bool aplicarEm(Saldos &s, const Transferencia &t, int bloco, long long quando, string &erro) {
    return aplicarTransacoes({t}, bloco, quando, s, erro, 0);
}

static string detalheCarona(const string &de, const string &para, int vagas, int preco, int partida, int chegada, int dia) {
    return de + "|" + para + "|" + to_string(vagas) + "|" + to_string(preco) + "|" + to_string(partida) + "|" +
           to_string(chegada) + "|" + to_string(instante(dia, partida));
}
