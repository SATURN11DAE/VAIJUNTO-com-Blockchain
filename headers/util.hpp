#pragma once

#include <cstdint>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

using namespace std;

// As empresas do consórcio. Os ids, de 0 a 4, são a posição nessa lista.
inline const vector<string> nomesServidores = {"Eriador", "Rhovanion", "Rohan", "Gondor", "Mordor"};
constexpr int numeroServidores = 5;
constexpr int quorumMinimo = 3;

// Máximo de trechos (caronas) em uma reserva de itinerário
constexpr size_t maximoTrechosPorReserva = 5;
constexpr long long bonusCadastroTokens = 200;

// ---- TEMPO E REGRAS DE CANCELAMENTO ----
// Estes valores são as regras ACORDADAS PELO CONSÓRCIO e fazem parte da validação do ledger: todos os nós
// precisam rodar a mesma versão, senão chegariam a saldos diferentes para o mesmo bloco.
//
// O horário de uma carona é o do fuso do consórcio (Brasília, UTC-3, sem horário de verão).
constexpr long long fusoDoConsorcioSegundos = -3 * 3600;

// Cancelamento feito pelo PASSAGEIRO, conforme a antecedência em relação à saída da carona:
//   24h ou mais          -> devolve 100%
//   de 2h até 24h        -> retém 20% (vai para o motorista)
//   menos de 2h (tardio) -> retém 50% (vai para o motorista)
//   depois da saída      -> não pode mais cancelar
// Cancelamento feito pelo MOTORISTA: sempre devolve 100%; se faltar menos de 2h, fica marcado como tardio.
constexpr long long antecedenciaSemRetencaoSegundos = 24 * 3600;
constexpr long long antecedenciaDoCancelamentoTardioSegundos = 2 * 3600;
constexpr int percentualRetidoNoCancelamentoProximo = 20;
constexpr int percentualRetidoNoCancelamentoTardio = 50;

// Uma carona só pode ser publicada com saída até esse tempo à frente
constexpr long long maximoAntecedenciaDeUmaCaronaSegundos = 366LL * 24 * 3600;

// O timestamp de um bloco, para quem VOTA nele (PREPARE), não pode diferir do relógio do nó mais que isso.
// Sem esse limite, quem propõe o bloco escolheria o "agora" das regras de cancelamento.
constexpr long long toleranciaDoRelogioDosBlocosSegundos = 60;

// Prefixos da API
inline const string prefixoConsorcio = "api/consorcio";
inline const string prefixoCliente = "api/cliente";

// Bloco preparado e não confirmado dentro desse prazo (em segundos) é descartado.
constexpr int segundosParaDescartarPendente = 10;

// Transação no ledger (com ou sem movimentação de tokens)
struct Transferencia {
    string tipo = "TRANSFERENCIA"; // Ex: "TRANSFERENCIA", "AVALIACAO", "CADASTRO" ou uma operação de carona (ver util.cpp)
    string origem;
    string destino;
    long long valor = 0;           // 0 = apenas registro no histórico (sem pagamento)
    string detalhe;                // Pode ser a nota da avaliação, id da viagem (CADASTRO: chave pública)
    long long nonce = 0;           // Número único por conta: impede reaproveitar uma transação assinada
    string assinatura;             // Ed25519 (hex) da origem sobre todos os campos acima (ver assinatura.hpp)
};

// Um bloco do ledger
struct Bloco {
    int indice = 0;
    long long timestamp = 0;
    string hash;               // SHA-256 do conteúdo desse bloco
    string hashAnterior;
    string proponente;         // Nó que montou o bloco
    vector<Transferencia> txs;
};

// Endereço de um nó da rede
struct NoDaRede {
    string nome;
    string host;
    int porta = 0;
};

// Carona oferecida por um motorista (um trecho: de uma cidade para outra)
struct Carona {
    string id;                 // "C<bloco>-<posição>", nasce da posição da transação no ledger
    string motorista;
    string de;
    string para;
    int vagas = 0;
    int vagasLivres = 0;
    long long preco = 0;       // Tokens por passageiro
    long long partida = 0;     // Horário de partida e chegada em HHMM (ex.: 1430), no fuso do consórcio
    long long chegada = 0;
    long long saida = 0;       // Instante da partida em segundos Unix; o ledger confere que bate com 'partida'
    bool canceladaTardiamente = false;   // o motorista cancelou com menos de 2h de antecedência
    string estado = "ABERTA";  // ABERTA | AGUARDANDO_CONFIRMACOES | CONCLUIDA | CANCELADA
};

// Vaga reservada por um passageiro. Os tokens ficam guardados aqui até a carona acabar.
struct Reserva {
    string id;                 // "R<bloco>-<posição>" (ou "R<bloco>-<posição>-<n>" nos trechos de um itinerário)
    string carona;             // id da carona
    string passageiro;
    string itinerario;         // "I<bloco>-<posição>" se nasceu de RESERVA_ITINERARIO; vazio se for reserva avulsa
    long long valor = 0;       // Tokens guardados (preço da carona no momento da reserva)
    long long retido = 0;      // Parte que ficou com o motorista porque o passageiro cancelou perto da saída
    bool tardio = false;       // O passageiro cancelou com menos de 2h de antecedência
    string estado = "ATIVA";   // ATIVA | AGUARDANDO_CONFIRMACAO | CANCELADA | CONCLUIDA
};

// Avaliação feita por um dos participantes de uma reserva concluída.
struct Avaliacao {
    string reserva;
    string carona;
    string avaliador;
    string avaliado;
    int nota = 0;              // 1 a 5 estrelas
    string comentario;
    long long timestamp = 0;   // timestamp do bloco que registrou a avaliação
};

// Tokens por conta
using SaldosPorConta = map<string, long long>;

// Tudo o que se deduz da cadeia: saldos, caronas e reservas.
// Nada disso é gravado em disco: é sempre refeito a partir dos blocos (como os saldos já eram).
// Herda do mapa de saldos para o código que só mexe nos saldos continuar igual.
struct Estado : SaldosPorConta {
    map<string, Carona> caronas;
    map<string, Reserva> reservas;
    map<string, string> chaves;                // conta -> chave pública (hex), vinda das transações CADASTRO
    map<string, set<long long>> noncesUsados;  // conta -> nonces que já apareceram no ledger
    vector<Avaliacao> avaliacoes;               // avaliações reconstruídas a partir das transações AVALIACAO
    set<string> avaliacoesRegistradas;          // reserva + avaliador: impede avaliar duas vezes a mesma viagem
};

using Saldos = Estado;

// Estado global de um nó
extern vector<NoDaRede> nosDaRede;  // Todos os nós, incluindo este
extern int meuId;                   // Valor de 0 a 4
extern string meuNome;              // nomesServidores[meuId]
extern string caminhoLedger;        // ledgers/ledger_<id>.json

extern vector<Bloco> cadeia;        // O ledger deste nó
extern mutex mutexCadeia;           // Protege a cadeia. Nunca segurar durante chamada de rede.

void logar(const string &mensagem);

// Regras do LEDGER
bool nomeContaValido(const string &nome);

// Horários em HHMM (ex.: 1430)
bool horarioValido(long long hhmm);                 // 0000 a 2359
long long minutosDoDia(long long hhmm);             // minutos desde 00:00
// Instante de chegada: saída + duração (chegada - partida, no mesmo dia)
long long instanteDeChegada(long long saida, long long partida, long long chegada);
long long instanteDeChegada(const Carona &carona);
// Quanto o passageiro perde ao cancelar com essa antecedência (em segundos antes da saída)
long long retencaoDoCancelamento(long long valor, long long antecedenciaSegundos);
bool cancelamentoTardio(long long antecedenciaSegundos);

// Separa o campo 'detalhe' de um itinerário ("C2-0,C2-1") nos ids das caronas, na ordem.
// Devolve vazio se o texto for vazio ou tiver algum id inválido (inclusive campo vazio entre vírgulas).
vector<string> idsDoItinerario(const string &detalhe);
string calcularHashDoBloco(const Bloco &bloco);
Bloco criarBlocoGenesis(); // Bloco 0, igual em todos os nós


// Confere QUEM mandou a transação: a conta precisa ter chave cadastrada, o nonce não pode ter sido
// usado e a assinatura precisa bater com a chave. (CADASTRO é assinada com a própria chave nova.)
// Se estiver tudo certo, registra o nonce (e a chave, no caso de CADASTRO) no estado.
bool conferirAutoria(const Transferencia &tx, Estado &estado, string &erro);

// Aplica transações sobre o estado (saldos, caronas e reservas).
// Falha se alguma for inválida (ex.: saldo insuficiente, carona lotada). Sem gasto duplo.
// 'primeiraPosicao' é a posição que a 1ª transação de 'txs' terá dentro do bloco: os ids de
// caronas e reservas dependem dela (ao testar uma transação isolada, informe onde ela vai cair).
// 'timestamp' é o do bloco: é o "agora" das regras de tempo (saída no futuro, prazo de cancelamento, conclusão).
bool aplicarTransacoes(const vector<Transferencia> &txs, int indice, long long timestamp, Saldos &saldos,
                       string &erro, int primeiraPosicao = 0);

// O bloco encaixa depois do anterior? Se encaixar, atualiza os saldos.
bool blocoValidoApos(const Bloco &anterior, const Bloco &bloco, Saldos &saldos, string &erro);

// Verifica a cadeia inteira (hashes, elos e saldos) e devolve os saldos finais.
bool cadeiaValida(const vector<Bloco> &cadeia, Saldos &saldos, string &erro);
