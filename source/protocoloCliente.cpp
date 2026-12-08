#include "protocolo.hpp"
#include "assinatura.hpp"
#include "httplib.h"

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <functional>
#include <future>
#include <set>
#include <stdexcept>

using namespace std;

// AUTENTICAÇÃO POR ASSINATURA (Ed25519), SEM LOGIN NO SERVIDOR
//
// O servidor NÃO guarda senha nem chave privada. Quem assina é o cliente (navegador ou terminal),
// com uma chave derivada de conta + senha. O servidor só conhece a chave PÚBLICA (ledger, transação CADASTRO).
//
//  - Escritas (POST/DELETE): o cliente manda X-Conta, X-Nonce e X-Assinatura (a assinatura cobre a
//    transação que este nó monta a partir da requisição). Em /rotas cada trecho leva nonce e
//    assinatura dentro do JSON. A assinatura é conferida em conferirAssinatura() e de novo por todos os nós.
//  - Leituras (GET autenticado): X-Conta, X-Timestamp e X-Assinatura sobre "método, caminho, timestamp, conta".

static void negarAcesso(httplib::Response &resposta, const string &motivo) {
    enviarJson(resposta, 401, {{"erro", motivo}});
}

// Estado (saldos, caronas, reservas e chaves) segundo a cadeia deste nó
static bool lerEstado(Saldos &estado, string &erro);

constexpr long long toleranciaDoRelogioSegundos = 300;

static bool autenticarRequisicao(const httplib::Request &requisicao, httplib::Response &resposta, string &conta) {
    conta = requisicao.get_header_value("X-Conta");
    if (!nomeContaValido(conta)) {
        negarAcesso(resposta, "Informe a conta no cabecalho X-Conta (e assine a requisicao)");
        return false;
    }

    // Escrita: a assinatura da transação é conferida pelo handler (conferirAssinatura)
    if (requisicao.method != "GET") return true;

    long long timestamp = 0;
    try {
        timestamp = stoll(requisicao.get_header_value("X-Timestamp"));
    } catch (...) {
        negarAcesso(resposta, "Falta X-Timestamp");
        return false;
    }
    long long agora = static_cast<long long>(time(nullptr));
    if (timestamp < agora - toleranciaDoRelogioSegundos || timestamp > agora + toleranciaDoRelogioSegundos) {
        negarAcesso(resposta, "Relogio fora de hora: confira a data e a hora do seu aparelho");
        return false;
    }

    Saldos estado;
    string erro;
    if (!lerEstado(estado, erro)) {
        enviarJson(resposta, 503, {{"erro", "minha cadeia esta invalida, aguarde"}});
        return false;
    }
    auto entradaChave = estado.chaves.find(conta);
    if (entradaChave == estado.chaves.end() ||
        !assinatura::verificar(entradaChave->second,
                               mensagemDaRequisicao("GET", requisicao.target, timestamp, conta),
                               requisicao.get_header_value("X-Assinatura"))) {
        negarAcesso(resposta, "Conta ou assinatura invalida");
        return false;
    }
    return true;
}

using HandlerAutenticado = function<void(const httplib::Request &, httplib::Response &, const string &conta)>;

// Envolve um handler para só executar se a requisição estiver autenticada.
static function<void(const httplib::Request &, httplib::Response &)> exigirAutenticacao(HandlerAutenticado handler) {
    return [handler](const httplib::Request &requisicao, httplib::Response &resposta) {
        string conta;
        if (autenticarRequisicao(requisicao, resposta, conta)) {
            handler(requisicao, resposta, conta);
        }
    };
}

// Estado (saldos, caronas e reservas) segundo a cadeia deste nó
static bool lerEstado(Saldos &estado, string &erro) {
    lock_guard<mutex> trava(mutexCadeia);
    return cadeiaValida(cadeia, estado, erro);
}

static Transferencia criarOperacao(const string &conta, const string &tipo, const string &destino,
                                   const string &detalhe = "") {
    Transferencia transacao;
    transacao.tipo = tipo;
    transacao.origem = conta; // Quem origina é sempre o usuário autenticado
    transacao.destino = destino;
    transacao.valor = 0;
    transacao.detalhe = detalhe;
    return transacao;
}

// Pega nonce e assinatura que o CLIENTE calculou. Dentro do JSON do item (rotas) ou nos cabeçalhos
// X-Nonce / X-Assinatura. O servidor não assina nada: só confere depois (conferirAssinatura).
static bool lerAutoria(const httplib::Request &requisicao, const json &item, Transferencia &transacao) {
    try {
        if (item.is_object() && item.contains("nonce") && item.contains("assinatura")) {
            transacao.nonce = item.at("nonce").get<long long>();
            transacao.assinatura = item.at("assinatura").get<string>();
        } else {
            transacao.nonce = stoll(requisicao.get_header_value("X-Nonce"));
            transacao.assinatura = requisicao.get_header_value("X-Assinatura");
        }
    } catch (...) {
        return false;
    }
    return transacao.nonce > 0 && !transacao.assinatura.empty();
}

static const string mensagemFaltaAutoria = "Falta a assinatura da transacao (X-Nonce e X-Assinatura)";

// Confere a assinatura ANTES de gastar uma rodada de consenso. Responde 401 se não passar.
// (Os nós conferem de novo ao validar o bloco: ninguém precisa confiar neste aqui.)
static bool conferirAssinatura(const Transferencia &transacao, httplib::Response &resposta) {
    Saldos estado;
    string erro;
    if (!lerEstado(estado, erro)) {
        enviarJson(resposta, 503, {{"erro", "minha cadeia esta invalida, aguarde"}});
        return false;
    }
    if (!conferirAutoria(transacao, estado, erro)) {
        negarAcesso(resposta, erro);
        return false;
    }
    return true;
}

// O id de uma carona/reserva nasce da posição no ledger (ver util.cpp): "C<bloco>-<posição>".
// O cliente só descobre a posição quando o bloco é confirmado, então o id volta na resposta.
static void acrescentarIdGerado(ResultadoProposta &resultado, const string &tipo) {
    if (resultado.codigoStatus != 200 || !resultado.corpo.contains("posicaoNoBloco")) return;

    string posicao = to_string(resultado.corpo.value("bloco", 0)) + "-" +
                     to_string(resultado.corpo.value("posicaoNoBloco", 0));
    if (tipo == "CARONA") resultado.corpo["idCarona"] = "C" + posicao;
    else if (tipo == "RESERVA") resultado.corpo["idReserva"] = "R" + posicao;
}

// Itinerário confirmado: devolve o id do itinerário e o id da reserva de cada trecho (mesma regra de
// util.cpp: "I<bloco>-<posição>" e "R<bloco>-<posição>-<n>")
static void acrescentarIdsDoItinerario(ResultadoProposta &resultado, const Transferencia &transacao) {
    if (resultado.codigoStatus != 200 || !resultado.corpo.contains("posicaoNoBloco")) return;

    string posicao = to_string(resultado.corpo.value("bloco", 0)) + "-" +
                     to_string(resultado.corpo.value("posicaoNoBloco", 0));
    size_t quantidadeDeTrechos = idsDoItinerario(transacao.detalhe).size();
    json idsReservas = json::array();
    for (size_t i = 0; i < quantidadeDeTrechos; i++) {
        idsReservas.push_back("R" + posicao + "-" + to_string(i));
    }
    resultado.corpo["idItinerario"] = "I" + posicao;
    resultado.corpo["idsReservas"] = idsReservas;
}

static void proporEResponder(httplib::Response &resposta, const Transferencia &transacao) {
    if (!conferirAssinatura(transacao, resposta)) return;

    ResultadoProposta resultado = proporTransacao(transacao);
    acrescentarIdGerado(resultado, transacao.tipo);
    if (transacao.tipo == "RESERVA_ITINERARIO") acrescentarIdsDoItinerario(resultado, transacao);
    enviarJson(resposta, resultado.codigoStatus, resultado.corpo);
}

// Um trecho oferecido pelo motorista
struct Trecho {
    string de;
    string para;
    long long vagas = 0;
    long long preco = 0;
    long long partida = 0;   // HHMM
    long long chegada = 0;   // HHMM
    long long saida = 0;     // instante da partida, em segundos Unix (o ledger confere contra 'partida')
};

static bool lerTrecho(const json &trechoJson, Trecho &trecho) {
    try {
        trecho.de = trechoJson.at("de").get<string>();
        trecho.para = trechoJson.at("para").get<string>();
        trecho.vagas = trechoJson.at("vagas").get<long long>();
        trecho.preco = trechoJson.at("preco").get<long long>();
        trecho.partida = trechoJson.at("partida").get<long long>();
        trecho.chegada = trechoJson.at("chegada").get<long long>();
        trecho.saida = trechoJson.at("saida").get<long long>();
        return true;
    } catch (...) {
        return false;
    }
}

// Texto que vai no campo 'detalhe' da transação CARONA
static string detalheDoTrecho(const Trecho &trecho) {
    return trecho.de + "|" + trecho.para + "|" + to_string(trecho.vagas) + "|" + to_string(trecho.preco) + "|" +
           to_string(trecho.partida) + "|" + to_string(trecho.chegada) + "|" + to_string(trecho.saida);
}

// BUSCA DE ITINERÁRIOS
// Um itinerário é uma sequência de caronas abertas que leva da origem ao destino.
// Em uma conexão, a próxima carona só pode sair depois da chegada da anterior.

struct Itinerario {
    vector<Carona> trechos;
    long long precoTotal = 0;
};

constexpr size_t maximoTrechosPorItinerario = 3;
constexpr size_t maximoItinerarios = 20;

static void procurarItinerarios(const Estado &estado, const string &conta, long long agora, const string &atual,
                                const string &destino, vector<Carona> &caminho,
                                set<string> &cidadesVisitadas, vector<Itinerario> &resultado) {
    for (const auto &entrada : estado.caronas) {
        const Carona &carona = entrada.second;
        if (carona.estado != "ABERTA" || carona.vagasLivres <= 0 || carona.motorista == conta) continue;
        if (carona.saida <= agora) continue;   // já saiu: não dá mais para reservar
        if (carona.de != atual || cidadesVisitadas.count(carona.para)) continue;
        if (!caminho.empty() && carona.saida < instanteDeChegada(caminho.back())) continue;

        caminho.push_back(carona);
        if (carona.para == destino) {
            Itinerario itinerario;
            itinerario.trechos = caminho;
            for (const auto &trecho : caminho) itinerario.precoTotal += trecho.preco;
            resultado.push_back(itinerario);
        } else if (caminho.size() < maximoTrechosPorItinerario) {
            cidadesVisitadas.insert(carona.para);
            procurarItinerarios(estado, conta, agora, carona.para, destino, caminho, cidadesVisitadas, resultado);
            cidadesVisitadas.erase(carona.para);
        }
        caminho.pop_back();
    }
}

// Impede dois cadastros simultâneos do mesmo nome (o segundo poderia sobrescrever a chave do primeiro)
struct ReservaDeNome {
    string conta;
    bool obtida = false;

    explicit ReservaDeNome(const string &nome) : conta(nome) {
        lock_guard<mutex> trava(mutexReservas());
        obtida = nomesReservados().insert(nome).second;
    }
    ~ReservaDeNome() {
        if (!obtida) return;
        lock_guard<mutex> trava(mutexReservas());
        nomesReservados().erase(conta);
    }
    ReservaDeNome(const ReservaDeNome &) = delete;
    ReservaDeNome &operator=(const ReservaDeNome &) = delete;

    static mutex &mutexReservas() { static mutex trava; return trava; }
    static set<string> &nomesReservados() { static set<string> nomes; return nomes; }
};

// ROTAS /api/cliente

void registrarRotasCliente(httplib::Server &servidor) {
    const string prefixo = "/" + prefixoCliente;

    // Cadastro: {"conta":"alice","chavePublica":"<64 hex>","nonce":123,"assinatura":"<128 hex>"}.
    // A chave pública sai da senha, no navegador/terminal. A assinatura é da própria chave nova.
    servidor.Post(prefixo + "/usuarios", [](const httplib::Request &requisicao, httplib::Response &resposta) {
        Transferencia transacao;
        try {
            json corpoJson = json::parse(requisicao.body);
            transacao = criarOperacao(corpoJson.at("conta").get<string>(), "CADASTRO", "",
                                      corpoJson.at("chavePublica").get<string>());
            transacao.nonce = corpoJson.at("nonce").get<long long>();
            transacao.assinatura = corpoJson.at("assinatura").get<string>();
        } catch (...) {
            return enviarJson(resposta, 400, {{"erro", "JSON invalido. Ex: {\"conta\":\"alice\",\"chavePublica\":\"...\",\"nonce\":1,\"assinatura\":\"...\"}"}});
        }
        if (!nomeContaValido(transacao.origem)) {
            return enviarJson(resposta, 400, {{"erro", "Nome invalido (letras, numeros, _ ou -; ate 32 caracteres)"}});
        }

        // Dois cadastros ao mesmo tempo com o mesmo nome: só o primeiro segue
        ReservaDeNome reserva(transacao.origem);
        if (!reserva.obtida) return enviarJson(resposta, 409, {{"erro", "Cadastro desse nome ja em andamento"}});

        {
            Saldos estado;
            string erro;
            if (!lerEstado(estado, erro)) {
                return enviarJson(resposta, 503, {{"erro", "minha cadeia esta invalida, aguarde"}});
            }
            if (estado.chaves.count(transacao.origem)) {
                return enviarJson(resposta, 409, {{"erro", "O nome \"" + transacao.origem + "\" ja esta em uso"}});
            }
        }

        proporEResponder(resposta, transacao);
    });

    // Chaves públicas registradas (sem autenticação: são públicas por natureza)
    servidor.Get(prefixo + "/usuarios", [](const httplib::Request &, httplib::Response &resposta) {
        Saldos estado;
        string erro;
        if (!lerEstado(estado, erro)) {
            return enviarJson(resposta, 503, {{"erro", "minha cadeia esta invalida, aguarde"}});
        }
        json listaUsuarios = json::array();
        for (const auto &[conta, chave] : estado.chaves) {
            listaUsuarios.push_back({{"conta", conta}, {"chavePublica", chave}});
        }
        enviarJson(resposta, 200, listaUsuarios);
    });

    // Avaliações públicas de uma conta, com média calculada a partir do ledger.
    servidor.Get(prefixo + "/usuarios/" + regexIdentificador + "/avaliacoes", [](const httplib::Request &requisicao, httplib::Response &resposta) {
        Saldos estado;
        string erro;
        if (!lerEstado(estado, erro)) {
            return enviarJson(resposta, 503, {{"erro", "minha cadeia esta invalida, aguarde"}});
        }

        string conta = requisicao.matches[1];
        json lista = json::array();
        long long soma = 0;
        for (const auto &avaliacao : estado.avaliacoes) {
            if (avaliacao.avaliado != conta) continue;
            soma += avaliacao.nota;
            lista.push_back({
                {"reserva", avaliacao.reserva},
                {"carona", avaliacao.carona},
                {"avaliador", avaliacao.avaliador},
                {"nota", avaliacao.nota},
                {"comentario", avaliacao.comentario},
                {"timestamp", avaliacao.timestamp}
            });
        }
        double media = lista.empty() ? 0.0 : static_cast<double>(soma) / lista.size();
        enviarJson(resposta, 200, {
            {"conta", conta},
            {"media", media},
            {"total", lista.size()},
            {"avaliacoes", lista}
        });
    });

    servidor.Get(prefixo + "/usuarios/" + regexIdentificador, [](const httplib::Request &requisicao, httplib::Response &resposta) {
        Saldos estado;
        string erro;
        if (!lerEstado(estado, erro)) {
            return enviarJson(resposta, 503, {{"erro", "minha cadeia esta invalida, aguarde"}});
        }
        string conta = requisicao.matches[1];
        auto entradaChave = estado.chaves.find(conta);
        if (entradaChave == estado.chaves.end()) {
            return enviarJson(resposta, 404, {{"erro", "Conta sem chave cadastrada"}, {"conta", conta}});
        }
        enviarJson(resposta, 200, {{"conta", conta}, {"chavePublica", entradaChave->second}});
    });

    servidor.Get(prefixo + "/eu", exigirAutenticacao([](const httplib::Request &, httplib::Response &resposta, const string &conta) {
        Saldos saldos;
        string erro;
        if (!lerEstado(saldos, erro)) {
            return enviarJson(resposta, 503, {{"erro", "minha cadeia esta invalida, aguarde"}});
        }

        auto entradaSaldo = saldos.find(conta);
        enviarJson(resposta, 200, {
            {"id", conta},
            {"nome", conta},
            {"saldo", entradaSaldo == saldos.end() ? 0 : entradaSaldo->second},
            {"chavePublica", saldos.chaves.count(conta) ? saldos.chaves.at(conta) : ""},
            {"servidor", meuNome}
        });
    }));

    // GET /itinerarios?origem=<cidade>&destino=<cidade>  (mais baratos primeiro)
    servidor.Get(prefixo + "/itinerarios", exigirAutenticacao([](const httplib::Request &requisicao, httplib::Response &resposta, const string &conta) {
        string origem = requisicao.get_param_value("origem");
        string destino = requisicao.get_param_value("destino");
        if (!nomeContaValido(origem) || !nomeContaValido(destino) || origem == destino) {
            return enviarJson(resposta, 400, {{"erro", "Use ?origem=<cidade>&destino=<outra cidade>"}});
        }

        Saldos estado;
        string erro;
        if (!lerEstado(estado, erro)) {
            return enviarJson(resposta, 503, {{"erro", "minha cadeia esta invalida, aguarde"}});
        }

        vector<Carona> caminho;
        set<string> cidadesVisitadas = {origem};
        vector<Itinerario> itinerarios;
        procurarItinerarios(estado, conta, static_cast<long long>(time(nullptr)), origem, destino, caminho, cidadesVisitadas, itinerarios);

        sort(itinerarios.begin(), itinerarios.end(), [](const Itinerario &a, const Itinerario &b) {
            if (a.precoTotal != b.precoTotal) return a.precoTotal < b.precoTotal;
            return a.trechos.size() < b.trechos.size();
        });
        if (itinerarios.size() > maximoItinerarios) itinerarios.resize(maximoItinerarios);

        json listaItinerarios = json::array();
        for (const auto &itinerario : itinerarios) {
            json trechosJson = json::array();
            for (const auto &trecho : itinerario.trechos) trechosJson.push_back(caronaParaJson(trecho));
            listaItinerarios.push_back({
                {"trechos", trechosJson},
                {"precoTotal", itinerario.precoTotal},
                {"chegada", itinerario.trechos.back().chegada}
            });
        }
        enviarJson(resposta, 200, listaItinerarios);
    }));

    // Oferece UMA carona (um trecho). Ex: {"de":"Aracaju","para":"Salvador","vagas":3,"preco":40,"partida":800,"chegada":1100,"saida":<segundos Unix da partida>}
    // partida/chegada são HHMM no fuso do consórcio (UTC-3); a saída precisa bater com a partida e estar no futuro.
    servidor.Post(prefixo + "/caronas", exigirAutenticacao([](const httplib::Request &requisicao, httplib::Response &resposta, const string &conta) {
        Trecho trecho;
        json corpoJson;
        try {
            corpoJson = json::parse(requisicao.body);
            if (!lerTrecho(corpoJson, trecho)) throw runtime_error("trecho");
        } catch (...) {
            return enviarJson(resposta, 400, {{"erro", "JSON invalido. Ex: {\"de\":\"Aracaju\",\"para\":\"Salvador\",\"vagas\":3,\"preco\":40,\"partida\":800,\"chegada\":1100,\"saida\":1893484800}"}});
        }

        Transferencia transacao = criarOperacao(conta, "CARONA", "", detalheDoTrecho(trecho));
        if (!lerAutoria(requisicao, corpoJson, transacao)) return negarAcesso(resposta, mensagemFaltaAutoria);
        proporEResponder(resposta, transacao);
    }));

    // Oferece uma ROTA: vários trechos seguidos do mesmo motorista. Ex: {"trechos":[{...},{...}]}
    // Cada trecho vira uma carona. Todos entram na fila juntos (normalmente caem no mesmo bloco),
    // mas não são atômicos: a resposta diz o que aconteceu com cada um.
    servidor.Post(prefixo + "/rotas", exigirAutenticacao([](const httplib::Request &requisicao, httplib::Response &resposta, const string &conta) {
        vector<Trecho> trechos;
        vector<Transferencia> transacoes;   // uma por trecho, já assinada pelo nó com a chave da sessão
        bool faltaAutoria = false;
        try {
            // O JSON precisa viver até o fim do laço (iterar direto sobre json::parse(...).at(...) usa um temporário destruído)
            const json corpoJson = json::parse(requisicao.body);
            for (const auto &trechoJson : corpoJson.at("trechos")) {
                Trecho trecho;
                if (!lerTrecho(trechoJson, trecho)) throw runtime_error("trecho");
                trechos.push_back(trecho);

                // Cada trecho é uma transação própria: o nó a assina com a chave da sessão
                Transferencia transacao = criarOperacao(conta, "CARONA", "", detalheDoTrecho(trecho));
                if (!lerAutoria(requisicao, trechoJson, transacao)) faltaAutoria = true;
                transacoes.push_back(transacao);
            }
        } catch (...) {
            return enviarJson(resposta, 400, {{"erro", "JSON invalido. Ex: {\"trechos\":[{\"de\":\"A\",\"para\":\"B\",\"vagas\":3,\"preco\":10,\"partida\":800,\"chegada\":900,\"saida\":1893484800}]}"}});
        }

        if (trechos.empty()) {
            return enviarJson(resposta, 400, {{"erro", "A rota precisa de ao menos um trecho"}});
        }

        // A rota é contínua: cada trecho sai de onde o anterior chegou, depois da chegada dele
        for (size_t i = 1; i < trechos.size(); i++) {
            if (trechos[i].de != trechos[i - 1].para ||
                trechos[i].saida < instanteDeChegada(trechos[i - 1].saida, trechos[i - 1].partida, trechos[i - 1].chegada)) {
                return enviarJson(resposta, 400, {{"erro", "Os trechos da rota nao se conectam"}, {"trecho", i}});
            }
        }

        if (faltaAutoria) {
            return negarAcesso(resposta, mensagemFaltaAutoria);
        }

        // Confere TODAS as assinaturas antes de propor qualquer uma (nada é enviado se alguma falhar)
        {
            Saldos estado;
            string erro;
            if (!lerEstado(estado, erro)) {
                return enviarJson(resposta, 503, {{"erro", "minha cadeia esta invalida, aguarde"}});
            }
            for (size_t i = 0; i < transacoes.size(); i++) {
                if (!conferirAutoria(transacoes[i], estado, erro)) {
                    return enviarJson(resposta, 401, {{"erro", erro}, {"trecho", i}});
                }
            }
        }

        vector<future<ResultadoProposta>> envios;
        for (const auto &transacao : transacoes) {
            envios.push_back(async(launch::async, [transacao] { return proporTransacao(transacao); }));
        }

        json resultados = json::array();
        bool todosConfirmados = true;
        for (auto &envio : envios) {
            ResultadoProposta resultado = envio.get();
            acrescentarIdGerado(resultado, "CARONA");
            todosConfirmados = todosConfirmados && resultado.codigoStatus == 200;
            resultados.push_back({{"status", resultado.codigoStatus}, {"resposta", resultado.corpo}});
        }
        enviarJson(resposta, todosConfirmados ? 200 : 409, {{"ok", todosConfirmados}, {"trechos", resultados}});
    }));

    // Caronas oferecidas pelo motorista autenticado, com os passageiros que têm reserva ativa
    servidor.Get(prefixo + "/caronas", exigirAutenticacao([](const httplib::Request &, httplib::Response &resposta, const string &conta) {
        Saldos estado;
        string erro;
        if (!lerEstado(estado, erro)) {
            return enviarJson(resposta, 503, {{"erro", "minha cadeia esta invalida, aguarde"}});
        }

        json listaCaronas = json::array();
        for (const auto &entrada : estado.caronas) {
            if (entrada.second.motorista != conta) continue;

            json caronaJson = caronaParaJson(entrada.second);
            caronaJson["passageiros"] = json::array();
            caronaJson["passageirosDetalhes"] = json::array();
            for (const auto &entradaReserva : estado.reservas) {
                const Reserva &reserva = entradaReserva.second;
                if (reserva.carona != entrada.first) continue;
                if (reserva.estado == "ATIVA" || reserva.estado == "AGUARDANDO_CONFIRMACAO") {
                    caronaJson["passageiros"].push_back(reserva.passageiro);
                }
                if (reserva.estado == "ATIVA" || reserva.estado == "AGUARDANDO_CONFIRMACAO" || reserva.estado == "CONCLUIDA") {
                    caronaJson["passageirosDetalhes"].push_back({
                        {"reserva", reserva.id}, {"passageiro", reserva.passageiro}, {"estado", reserva.estado}
                    });
                }
            }
            listaCaronas.push_back(caronaJson);
        }
        enviarJson(resposta, 200, listaCaronas);
    }));

    // O motorista cancela a carona: todos os passageiros recebem os tokens de volta
    servidor.Delete(prefixo + "/caronas/" + regexIdentificador, exigirAutenticacao([](const httplib::Request &requisicao, httplib::Response &resposta, const string &conta) {
        Transferencia transacao = criarOperacao(conta, "CANCELAR_CARONA", requisicao.matches[1]);
        if (!lerAutoria(requisicao, json(), transacao)) return negarAcesso(resposta, mensagemFaltaAutoria);
        proporEResponder(resposta, transacao);
    }));

    // O motorista conclui a carona: os tokens guardados nas reservas vão para ele
    servidor.Post(prefixo + "/caronas/" + regexIdentificador + "/concluir", exigirAutenticacao([](const httplib::Request &requisicao, httplib::Response &resposta, const string &conta) {
        Transferencia transacao = criarOperacao(conta, "CONCLUIR_CARONA", requisicao.matches[1]);
        if (!lerAutoria(requisicao, json(), transacao)) return negarAcesso(resposta, mensagemFaltaAutoria);
        proporEResponder(resposta, transacao);
    }));

    // O passageiro confirma individualmente a conclusão da viagem.
    servidor.Post(prefixo + "/passagens/" + regexIdentificador + "/confirmar", exigirAutenticacao([](const httplib::Request &requisicao, httplib::Response &resposta, const string &conta) {
        Transferencia transacao = criarOperacao(conta, "CONFIRMAR_VIAGEM", requisicao.matches[1]);
        if (!lerAutoria(requisicao, json(), transacao)) return negarAcesso(resposta, mensagemFaltaAutoria);
        proporEResponder(resposta, transacao);
    }));

    // Reservas (vagas) do passageiro autenticado, com o estado atual de cada uma
    servidor.Get(prefixo + "/passagens", exigirAutenticacao([](const httplib::Request &, httplib::Response &resposta, const string &conta) {
        Saldos estado;
        string erro;
        if (!lerEstado(estado, erro)) {
            return enviarJson(resposta, 503, {{"erro", "minha cadeia esta invalida, aguarde"}});
        }

        json listaPassagens = json::array();
        for (const auto &entrada : estado.reservas) {
            if (entrada.second.passageiro == conta) listaPassagens.push_back(reservaParaJson(entrada.second));
        }
        enviarJson(resposta, 200, listaPassagens);
    }));

    // Reserva um ITINERÁRIO inteiro (vários trechos) de forma atômica: ou todos os trechos são reservados
    // no mesmo bloco, ou nenhum é. Ex: {"caronas":["C2-0","C2-1"]} (na ordem da viagem).
    // A resposta traz idItinerario e idsReservas. Cancelar: DELETE /itinerarios/<idItinerario>.
    servidor.Post(prefixo + "/itinerarios", exigirAutenticacao([](const httplib::Request &requisicao, httplib::Response &resposta, const string &conta) {
        string detalhe;   // ids separados por vírgula: é o texto que o cliente assina
        try {
            const json corpoJson = json::parse(requisicao.body);
            for (const auto &idCarona : corpoJson.at("caronas")) {
                if (!detalhe.empty()) detalhe += ",";
                detalhe += idCarona.get<string>();
            }
        } catch (...) {
            return enviarJson(resposta, 400, {{"erro", "JSON invalido. Ex: {\"caronas\":[\"C2-0\",\"C2-1\"]}"}});
        }

        vector<string> ids = idsDoItinerario(detalhe);
        if (ids.empty() || ids.size() > maximoTrechosPorReserva) {
            return enviarJson(resposta, 400, {{"erro", "Informe de 1 a " + to_string(maximoTrechosPorReserva) + " ids de carona validos"}});
        }

        Transferencia transacao = criarOperacao(conta, "RESERVA_ITINERARIO", "", detalhe);
        if (!lerAutoria(requisicao, json(), transacao)) return negarAcesso(resposta, mensagemFaltaAutoria);
        proporEResponder(resposta, transacao);
    }));

    // O passageiro cancela o itinerário inteiro: todos os trechos ainda ativos voltam em tokens
    servidor.Delete(prefixo + "/itinerarios/" + regexIdentificador, exigirAutenticacao([](const httplib::Request &requisicao, httplib::Response &resposta, const string &conta) {
        Transferencia transacao = criarOperacao(conta, "CANCELAR_ITINERARIO", requisicao.matches[1]);
        if (!lerAutoria(requisicao, json(), transacao)) return negarAcesso(resposta, mensagemFaltaAutoria);
        proporEResponder(resposta, transacao);
    }));

    // Reservas concluídas que a conta ainda pode avaliar (como passageiro ou motorista).
    servidor.Get(prefixo + "/avaliacoes/pendentes", exigirAutenticacao([](const httplib::Request &, httplib::Response &resposta, const string &conta) {
        Saldos estado;
        string erro;
        if (!lerEstado(estado, erro)) {
            return enviarJson(resposta, 503, {{"erro", "minha cadeia esta invalida, aguarde"}});
        }

        json lista = json::array();
        for (const auto &entrada : estado.reservas) {
            const Reserva &reserva = entrada.second;
            if (reserva.estado != "CONCLUIDA" ||
                estado.avaliacoesRegistradas.count(reserva.id + "|" + conta)) continue;

            auto carona = estado.caronas.find(reserva.carona);
            if (carona == estado.caronas.end()) continue;

            string avaliado;
            if (reserva.passageiro == conta) avaliado = carona->second.motorista;
            else if (carona->second.motorista == conta) avaliado = reserva.passageiro;
            else continue;

            lista.push_back({
                {"reserva", reserva.id},
                {"carona", reserva.carona},
                {"avaliado", avaliado},
                {"de", carona->second.de},
                {"para", carona->second.para},
                {"saida", carona->second.saida}
            });
        }
        enviarJson(resposta, 200, lista);
    }));

    // Registra uma avaliação assinada: {"reserva":"R...","avaliado":"conta","nota":1..5,"comentario":"..."}.
    // O ledger confirma que a viagem foi concluída, que a conta participou e que ainda não avaliou.
    servidor.Post(prefixo + "/avaliacoes", exigirAutenticacao([](const httplib::Request &requisicao, httplib::Response &resposta, const string &conta) {
        Transferencia transacao;
        try {
            json corpoJson = json::parse(requisicao.body);
            string reserva = corpoJson.at("reserva").get<string>();
            string avaliado = corpoJson.at("avaliado").get<string>();
            long long nota = corpoJson.at("nota").get<long long>();
            string comentario = corpoJson.value("comentario", "");
            if (!nomeContaValido(reserva) || !nomeContaValido(avaliado) || nota < 1 || nota > 5 || comentario.size() > 80) {
                return enviarJson(resposta, 400, {{"erro", "Informe reserva válida, conta avaliada, nota de 1 a 5 e comentário de até 80 caracteres"}});
            }
            transacao = criarOperacao(conta, "AVALIACAO", avaliado,
                                      reserva + "|" + to_string(nota) + "|" + comentario);
            if (!lerAutoria(requisicao, corpoJson, transacao)) return negarAcesso(resposta, mensagemFaltaAutoria);
        } catch (...) {
            return enviarJson(resposta, 400, {{"erro", "JSON inválido. Ex: {\"reserva\":\"R2-0\",\"avaliado\":\"motorista\",\"nota\":5,\"nonce\":1,\"assinatura\":\"...\"}"}});
        }
        proporEResponder(resposta, transacao);
    }));

    // Registra uma transação no ledger: pagamento (valor > 0), evento (valor == 0) ou operação de carona.
    // Reservar uma vaga: {"tipo":"RESERVA","destino":"<id da carona>"}.
    // A requisição espera o bloco ser fechado (janela de agrupamento) e decidido pelo consenso.
    servidor.Post(prefixo + "/reservas", exigirAutenticacao([](const httplib::Request &requisicao, httplib::Response &resposta, const string &conta) {
        Transferencia transacao;
        transacao.origem = conta; // Quem origina é sempre o usuário autenticado
        bool temAutoria = false;

        try {
            json corpoJson = json::parse(requisicao.body);
            if (corpoJson.contains("origem") && corpoJson["origem"].get<string>() != conta) {
                return enviarJson(resposta, 403, {{"erro", "so e possivel operar em nome da propria conta"}});
            }

            transacao.tipo = corpoJson.value("tipo", "TRANSFERENCIA");
            transacao.destino = corpoJson.value("destino", "");
            transacao.valor = corpoJson.value("valor", 0LL);
            transacao.detalhe = corpoJson.value("detalhe", "");
            temAutoria = lerAutoria(requisicao, corpoJson, transacao);
        } catch (...) {
            return enviarJson(resposta, 400, {{"erro", "JSON invalido. Ex: {\"destino\":\"motorista1\",\"valor\":30}"}});
        }

        if (!temAutoria) return negarAcesso(resposta, mensagemFaltaAutoria);
        proporEResponder(resposta, transacao);
    }));

    servidor.Get(prefixo + "/reservas", exigirAutenticacao([](const httplib::Request &, httplib::Response &resposta, const string &conta) {
        lock_guard<mutex> trava(mutexCadeia);
        json listaReservas = json::array();

        for (size_t i = 1; i < cadeia.size(); i++) {
            for (const auto &tx : cadeia[i].txs) {
                if (tx.origem == conta || tx.destino == conta) {
                    listaReservas.push_back({
                        {"id", cadeia[i].hash},
                        {"bloco", cadeia[i].indice},
                        {"timestamp", cadeia[i].timestamp},
                        {"tipo", tx.tipo},
                        {"origem", tx.origem},
                        {"destino", tx.destino},
                        {"valor", tx.valor},
                        {"detalhe", tx.detalhe}
                    });
                }
            }
        }
        enviarJson(resposta, 200, listaReservas);
    }));

    // O passageiro cancela a reserva (id vem de POST /reservas ou GET /passagens): recebe os tokens de volta
    servidor.Delete(prefixo + "/reservas/" + regexIdentificador, exigirAutenticacao([](const httplib::Request &requisicao, httplib::Response &resposta, const string &conta) {
        Transferencia transacao = criarOperacao(conta, "CANCELAR_RESERVA", requisicao.matches[1]);
        if (!lerAutoria(requisicao, json(), transacao)) return negarAcesso(resposta, mensagemFaltaAutoria);
        proporEResponder(resposta, transacao);
    }));
}
