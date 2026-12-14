# VaiJunto: Consórcio de Caronas com Blockchain

Ledger distribuído, permissionado e implementado do zero em C++17 para um consórcio de caronas compartilhadas.
Cinco empresas (Eriador, Rhovanion, Rohan, Gondor e Mordor) operam um nó cada uma. Os nós mantêm uma cópia
idêntica do histórico, concordam sobre cada novo bloco por **quórum de 3 de 5** e rejeitam qualquer histórico adulterado.
Moeda digital, reservas atômicas de itinerário, pagamento em custódia, regras de cancelamento e reputação vivem **dentro do ledger**:
nenhuma empresa sozinha pode alterá-los.

> **Estado atual:** consenso prepare/commit/rollback com quórum 3/5, ledger com hash encadeado, assinaturas Ed25519 em todas as
> operações de usuário e entre nós, sincronização por maioria bloco a bloco, moeda com bônus de cadastro, reserva atômica de itinerário
> (tudo ou nada), custódia e liberação do pagamento, cancelamento com retenção, avaliações, painel web, cliente web, cliente de terminal e
> console do servidor com comando de adulteração para demonstração.

## Sumário

### Informações gerais
- [Mapa do barema](#mapa-do-barema)
- [Requisitos e compilação](#requisitos-e-compilação)
- [Como rodar](#como-rodar)
- [Estrutura do projeto](#estrutura-do-projeto)

### Funcionamento do sistema
1. [Arquitetura e plataforma](#1-arquitetura-e-plataforma)
2. [Consenso e disponibilidade](#2-consenso-e-disponibilidade)
3. [Imutabilidade e adulteração](#3-imutabilidade-e-adulteração)
4. [Moeda digital e gasto duplo](#4-moeda-digital-e-gasto-duplo)
5. [Pagamento do itinerário](#5-pagamento-do-itinerário)
6. [Regras de cancelamento](#6-regras-de-cancelamento)
7. [Reputação](#7-reputação)
8. [Identidade e assinatura](#8-identidade-e-assinatura)
9. [Auditoria](#9-auditoria)
10. [Testes](#10-testes)
11. [Emulação com Docker em vários computadores](#11-emulação-com-docker-em-vários-computadores)

### Referência técnica
- [API do cliente](#api-do-cliente)
- [API entre nós (consórcio)](#api-entre-nós-consórcio)
- [Referências](#referências)

---

## Mapa do barema

| # | Item do barema | Onde está neste README | Código principal |
|---|---|---|---|
| 1 | Arquitetura e plataforma | [Seção 1](#1-arquitetura-e-plataforma) | `main.cpp`, `protocoloConsorcio.cpp` |
| 2 | Consenso e disponibilidade | [Seção 2](#2-consenso-e-disponibilidade) | `protocoloConsorcio.cpp`, `escolhaDeCadeia.hpp` |
| 3 | Imutabilidade e adulteração | [Seção 3](#3-imutabilidade-e-adulteração) | `util.cpp` (`calcularHashDoBloco`, `cadeiaValida`), `escolhaDeCadeia.hpp` |
| 4 | Moeda digital e gasto duplo | [Seção 4](#4-moeda-digital-e-gasto-duplo) | `util.cpp` (`aplicarTransacoes`, `conferirAutoria`) |
| 5 | Pagamento do itinerário | [Seção 5](#5-pagamento-do-itinerário) | `util.cpp` (`reservarItinerario`, `encerrarCarona`, `confirmarViagem`) |
| 6 | Regras de cancelamento | [Seção 6](#6-regras-de-cancelamento) | `util.cpp` (`cancelarReservaPeloPassageiro`), `util.hpp` (constantes) |
| 7 | Reputação | [Seção 7](#7-reputação) | `util.cpp` (`registrarAvaliacao`) |
| 8 | Identidade e assinatura | [Seção 8](#8-identidade-e-assinatura) | `assinatura.cpp`, `io.cpp` (autenticação entre nós) |
| 9 | Auditoria | [Seção 9](#9-auditoria) | `GET /api/consorcio/chain`, `painel.hpp` |
| 10 | Testes | [Seção 10](#10-testes) | `testes/teste_ledger.cpp`, `testes/teste_rede.cpp` |
| 11 | Emulação | [Seção 11](#11-emulação-com-docker-em-vários-computadores) | `terminalServidor.cpp` |

---

## Requisitos e compilação

O projeto precisa de um ambiente Linux (por exemplo, Ubuntu ou WSL com Ubuntu), `make`, um compilador C++ com suporte a C++17 e `pthread`.

No Ubuntu/WSL, instale as ferramentas de compilação:

```bash
sudo apt update
sudo apt install build-essential
```

As bibliotecas utilizadas pelo projeto já estão incluídas no repositório:

| Biblioteca | Uso |
|---|---|
| [cpp-httplib](https://github.com/yhirose/cpp-httplib) (`httplib.h`) | servidor e cliente HTTP |
| [nlohmann/json](https://github.com/nlohmann/json) (`json.hpp`) | JSON |
| [TweetNaCl](https://tweetnacl.cr.yp.to/) (`tweetnacl.c`) | Ed25519 no servidor; no navegador, `nacl.js` (TweetNaCl-js) |

O SHA-256 é uma implementação própria (`sha256.hpp`).

Na raiz do projeto, compile os programas usando todos os núcleos disponíveis:

```bash
make -j$(nproc)
```

Esse comando gera os executáveis necessários. Não é preciso executar `make clean` antes de uma compilação normal. Caso queira remover os arquivos compilados e recomeçar do zero, use `make clean` e depois compile novamente.

| Binário | Função |
|---|---|
| `vaijunto_no` | nó do consórcio |
| `vaijunto_cli` | cliente de terminal para passageiros e motoristas |

## Como rodar

### 1. Compilar o projeto

Na raiz do repositório, execute:

```bash
make -j$(nproc)
```

Aguarde a compilação terminar antes de iniciar o nó.

### 2. Iniciar um nó

Para iniciar o nó de uma das cinco empresas, execute:

```bash
make executar ID=0
```

O parâmetro `ID` identifica qual nó será iniciado:

| ID | Empresa |
|---:|---|
| `0` | Eriador |
| `1` | Rhovanion |
| `2` | Rohan |
| `3` | Gondor |
| `4` | Mordor |

Portanto, para iniciar outra empresa, basta alterar o valor de `ID`. Por exemplo:

```bash
make executar ID=2
```

Cada computador/instância deve iniciar o nó com seu próprio ID. Não inicie duas instâncias com o mesmo ID na mesma rede. Para executar mais de um nó na mesma máquina, abra um terminal separado para cada instância e utilize IDs diferentes.

As chaves dos nós utilizadas na execução são definidas na configuração do projeto/Makefile. Assim, **não é necessário gerar manualmente cinco pares de chaves nem configurar `VAIJUNTO_NO_PRIVADA` para seguir esse procedimento**.

### 3. Acessar as interfaces

Depois que o nó iniciar, as interfaces ficam disponíveis no endereço e na porta configurados para aquele nó:

| Interface | Como acessar |
|---|---|
| **Painel da rede** | `http://<host>:<porta>/` |
| **Cliente web** | `http://<host>:<porta>/cliente` |
| **Console do servidor** | utilize o terminal em que o nó foi iniciado e digite `ajuda` |
| **Cliente de terminal** | execute `./vaijunto_cli` ou informe os endereços dos nós conforme a configuração da rede |

O painel permite acompanhar os blocos, saldos, nós ativos e a sincronização. O cliente web permite realizar cadastro, buscar caronas, reservar, cancelar e avaliar.

### 4. Comandos dos terminais

No **console do servidor**, os principais comandos são:

```text
estado
cadeia [n]
bloco <i>
saldos
usuarios
pendentes
requisicoes [n]
verbose on|off
peers
sincronizar
adulterar [i]
sair
```

No **cliente de terminal**, digite `ajuda` para consultar os comandos disponíveis, incluindo cadastro, consulta de usuário, criação e busca de caronas, reservas, cancelamentos, confirmação de viagem, avaliações e histórico.

> **Atenção:** comandos administrativos como `sincronizar` e `adulterar` devem ser executados no console do servidor. As rotas administrativas do consórcio exigem autenticação de nó e não podem ser chamadas pelo cliente comum.

---

## Estrutura do projeto

```
main.cpp                 inicialização do nó (lê id e endereços, chaves, ledger, threads, servidor HTTP)
util.hpp / util.cpp      tipos do ledger (Bloco, Transferencia, Carona, Reserva, Estado), constantes do
                         consórcio e TODAS as regras de validação (hash, saldos, caronas, cancelamento)
sha256.hpp               SHA-256 implementado do zero
assinatura.hpp / .cpp    Ed25519 (TweetNaCl): chaves, assinar, verificar, derivação por senha
io.hpp / io.cpp          JSON <-> ledger, persistência em disco, autenticação entre nós, cliente HTTP
protocolo.hpp            interface do consenso, da sincronização e do servidor
protocoloConsorcio.cpp   consenso (prepare/commit/rollback), agrupamento em blocos, sincronização, rotas /api/consorcio
protocoloCliente.cpp     rotas /api/cliente (usuários, caronas, itinerários, reservas, avaliações)
escolhaDeCadeia.hpp      escolha da cadeia por apoio dos vizinhos (função pura)
terminalServidor.cpp     console interativo do nó
terminalCliente.cpp      cliente de terminal (programa separado)
painel.hpp               painel web da rede (HTML embutido)
clienteWeb.hpp           cliente web (HTML/JS embutido; assina no navegador)
naclWeb.hpp              TweetNaCl-js embutido, servido em /nacl.js
stub_assinatura.cpp      stub de assinatura, só para testar as regras do ledger sem criptografia
bibliotecas/             httplib.h, json.hpp, tweetnacl.c/.h
testes/                  testes de unidade e de integração, com Makefile.testes
ledgers/                 ledger_<id>.json de cada nó (gerado em execução)
imagens/                 imagens do painel e do cliente web (opcional)
imgs/                  diagramas usados neste README (PNG)
```

---

## 1. Arquitetura e plataforma

### Quem são os nós e quem os opera

A rede tem **exatamente cinco nós**, um por empresa do consórcio. O id (0 a 4) é a posição na lista `nomesServidores`:

| Id | Empresa | Operada por |
|---|---|---|
| 0 | Eriador | empresa Eriador |
| 1 | Rhovanion | empresa Rhovanion |
| 2 | Rohan | empresa Rohan |
| 3 | Gondor | empresa Gondor |
| 4 | Mordor | empresa Mordor |

Todos rodam **o mesmo programa** (`vaijunto_no`), e o que muda é o ID selecionado e a identidade criptográfica configurada para aquele nó. Não há nó coordenador, líder fixo nem banco compartilhado:
cada nó guarda sua cópia completa do ledger.

![Arquitetura: usuários, cinco nós permissionados com quórum 3/5 e API entre nós assinada](imgs/01_arquitetura.png)

### Como os servidores das empresas se integram ao ledger

O "servidor da empresa" **é** o nó do ledger: ele expõe duas APIs na mesma porta.

| API | Quem usa | Autenticação |
|---|---|---|
| `/api/cliente` | motoristas e passageiros daquela empresa (ou de qualquer uma: a conta vale em todos os nós) | assinatura Ed25519 do **usuário** em cada escrita |
| `/api/consorcio` | os outros quatro nós | assinatura Ed25519 do **nó** na requisição e na resposta |

Um usuário pode falar com qualquer nó. Como todos têm o mesmo ledger, a resposta é a mesma. O nó que recebe a transação atua como
**proponente** daquele bloco; não é um papel fixo.

### Plataforma: implementação própria e rede permissionada

| Decisão | Escolha | Motivo |
|---|---|---|
| Plataforma | **implementação própria** (C++17, HTTP + JSON) | o problema pede entender e demonstrar consenso, hash encadeado e validação; frameworks escondem isso |
| Tipo de rede | **permissionada** | os participantes são cinco empresas conhecidas; a comunicação entre nós é autenticada pelas identidades configuradas no projeto |
| Consenso | quórum 3/5 sobre blocos, no desenho prepare/commit/rollback | sem mineração: não há custo de energia nem tempo de bloco imprevisível |
| Moeda | tokens emitidos pelo próprio ledger | o consórcio acorda as regras; não depende de cripto pública |

Uma rede **pública** exigiria prova de trabalho ou de participação para resistir a participantes anônimos, o que é desnecessário aqui.

### Dados que cada nó mantém

| Dado | Onde fica | Observação |
|---|---|---|
| Cadeia de blocos | `ledgers/ledger_<id>.json` em **cada** nó | cópia completa, gravada com arquivo temporário e `rename` (atômico) |
| Saldos, caronas, reservas, chaves públicas, nonces, avaliações | **só em memória**, refeitos da cadeia | nada disso é gravado em disco: é sempre recalculado ao validar a cadeia |
| Blocos pendentes (preparados e não confirmados) | memória | expiram em 10 s |
| Chaves dos nós | definidas na configuração do projeto/Makefile | utilizadas para autenticar a comunicação entre nós |
| Chave privada do usuário | **nunca chega ao servidor** | ver [Seção 8](#8-identidade-e-assinatura) |

---

## 2. Consenso e disponibilidade

### Mecanismo

Os nós não mineram. Eles concordam sobre cada bloco por **votação com quórum de 3 em 5**, em duas fases, no mesmo desenho do commit em duas fases
(o "id da transação" é o **hash do bloco**):

Visão geral:

![Visão geral do consenso: o proponente pede votos, conta e decide entre commit e rollback](imgs/05b_consenso_simples.png)

Fluxo detalhado, com os nomes das funções e dos códigos HTTP:

![Diagrama de sequência do consenso prepare/commit/rollback com quórum 3/5](imgs/05_consenso.png)

**Como concordam sobre a ordem.** A ordem é o **índice do bloco**. Cada nó só aprova **um bloco pendente por índice**
(`indiceReservadoPorOutroBloco`). Dois quóruns de 3 em 5 sempre compartilham ao menos um nó, e esse nó votou em um único bloco para aquele índice,
então **dois blocos diferentes nunca recebem quórum para o mesmo índice**. Se dois proponentes disputam, os votos se dividem, ambos podem
falhar e cada um refaz o lote (até 3 tentativas, com espera diferente por nó e sincronização entre elas).

**O que o voto confere.** Antes de aprovar, cada nó revalida a **própria cadeia inteira** e depois o bloco: elos de hash, assinaturas,
nonces, saldos, vagas e regras de tempo. Um proponente malicioso não consegue criar tokens nem mexer em conta alheia, porque os outros recusam.

**Ciclo de vida do bloco pendente.** Um voto favorável guarda o bloco como `PREPARADA`, reservando o índice. Dali ele só pode virar
`CONFIRMADA` (commit), ser `DESCARTADA` (rollback) ou expirar após 10 s sem commit.

![Estados de um bloco no voto: preparada, confirmada ou descartada](imgs/06_pendente.png)

**Agrupamento em blocos.** As transações entram numa fila. O bloco fecha quando a transação mais antiga completa 1 s de espera ou a fila chega
a 50 (`janelaAgrupamentoMs`, `maximoTransacoesPorBloco`). Cada transação é testada sobre o estado já alterado pelas anteriores do lote; as inválidas
recebem seu próprio **409** e não derrubam as demais.

![Fila de transações, thread agrupadora e resposta a cada cliente](imgs/04_agrupamento.png)

Na prática, o tamanho do bloco depende da carga:

![Cenários de agrupamento: 1, 40 e 120 transações chegando juntas](imgs/04b_cenarios.png)

**Relógio.** O timestamp do bloco é o "agora" das regras de cancelamento. Quem **vota** exige que ele esteja a no máximo 60 s do seu relógio
(`toleranciaDoRelogioDosBlocosSegundos`). Os computadores da rede precisam de relógios sincronizados (NTP).

### Quantos nós podem falhar

| Nós fora do ar | A rede... |
|---|---|
| 0 | opera normalmente |
| 1 ou 2 | **continua aceitando e confirmando transações**: o proponente, mais os dois nós vivos, ainda formam 3 votos |
| 3 ou mais | **não confirma nada** (503 `sem quorum`). As leituras continuam funcionando, porque cada nó vivo tem o ledger |

**Até 2 nós** podem falhar (parada). Os votos dos vizinhos são consultados **em paralelo**, então um nó fora do ar custa um timeout
(conexão 1 s, leitura 2 s) e não um por nó.

Limite honesto: o protocolo tolera nós **parados** (falha por queda), não nós bizantinos. Um nó malicioso não consegue forjar transações nem impor
histórico (ver [Seção 3](#3-imutabilidade-e-adulteração)), mas o protocolo não foi desenhado para provar segurança com mais de dois nós maliciosos coordenados.

### O que acontece quando um nó volta

1. A tarefa `vigiarCadeia` roda **a cada 3 s** e chama `sincronizarComVizinhos`.
2. O nó baixa a cadeia dos vizinhos (`GET /chain`), descarta as inválidas e escolhe **bloco a bloco** o que tem mais apoio
   (função pura em `escolhaDeCadeia.hpp`).
3. Bloco que o nó **não tem** só entra se houver quórum: contando o próprio nó, ao menos 3 nós o têm (`apoioMinimoParaAdotar = 2` vizinhos).
4. Se um `commit` chega a um nó atrasado (`Atrasado`), ele sincroniza antes de gravar.
5. Um bloco preparado e não confirmado em 10 s é descartado (`segundosParaDescartarPendente`).

Resultado: o nó atrasado se atualiza sozinho, sem intervenção, e o commit perdido por queda de um nó é recuperado pela sincronização.

![Sincronização por maioria: validação das cadeias dos vizinhos e escolha bloco a bloco](imgs/07_sincronizacao_maioria.png)

---

## 3. Imutabilidade e adulteração

### Como registros confirmados não podem ser alterados

1. **Hash encadeado.** O hash de cada bloco (SHA-256) cobre índice, timestamp, `hashAnterior`, proponente e **todos os campos de todas as transações**,
   inclusive nonce e assinatura. Cada campo entra como `<tamanho>:<valor>;`, então nenhum conteúdo consegue imitar a fronteira entre campos.
   Mudar um byte de um bloco antigo muda o hash dele e quebra o elo de todos os seguintes.
2. **Assinaturas.** Mesmo recalculando todos os hashes, quem adultera não consegue refazer a assinatura Ed25519 do usuário
   (`valor`, `destino`, `detalhe` e `nonce` estão cobertos). Alterar uma transação invalida a assinatura.
3. **Revalidação total.** Todo nó revalida a cadeia inteira (hashes, elos, assinaturas, nonces, saldos) a cada requisição e a cada voto.
4. **Bloco confirmado não volta atrás.** `DELETE .../reservas/{hash}` num bloco já confirmado responde **409** ("o ledger é imutável").
5. **Maioria decide.** A sincronização só troca um bloco que o nó já tem se **mais vizinhos** defenderem outro bloco do que concordarem com ele.
   Em empate ou dúvida, o nó fica com o que tem. Uma cadeia falsa **mais longa não vence** (a regra antiga "adota a mais longa e válida" foi abandonada).

### Como o hash é calculado (SHA-256 próprio)

O SHA-256 foi implementado do zero em `sha256.hpp`. A mensagem é preenchida até um múltiplo de 512 bits e cada bloco de 64 bytes passa por expansão
e 64 rodadas de mistura, produzindo 64 caracteres hexadecimais:

![Fluxo do SHA-256: preenchimento, expansão, embaralhamento e formatação](imgs/08_sha256_fluxo.png)

![Preenchimento da mensagem: byte 0x80, zeros e tamanho em 8 bytes](imgs/09_sha256_preenchimento.png)

### O que acontece quando um nó adultera o próprio histórico

Dois casos, ambos tratados por `sincronizarComVizinhos`:

| Adulteração | Detecção | Reação |
|---|---|---|
| Altera um valor e **não** recalcula hashes | `cadeiaValida` falha ("Hash inválido") | o nó marca a própria cadeia como inválida, **ignora-a** e a refaz do gênesis pela maioria dos vizinhos |
| Apaga/altera transação e **recalcula** os hashes (cadeia válida, mesmo tamanho) | no bloco adulterado, os vizinhos têm outro hash; mais vizinhos defendem a versão deles | o nó descarta os blocos divergentes e adota a versão da maioria |
| Nó sozinho, sem vizinhos suficientes | `vigiarCadeia` vê a cadeia inválida | volta ao gênesis e tenta de novo na rodada seguinte (3 s) |

Além disso, os outros nós **rejeitam a cadeia adulterada** ao sincronizar: ela nem entra na contagem (`Cadeia de X REJEITADA`), e o nó adulterado
não consegue votar num bloco novo, porque a própria validação dele falha (503 "minha cadeia está inválida").

### Como demonstrar

```text
# console do nó (digite no terminal do nó 2, por exemplo)
> adulterar 1          # soma 1000 ao valor da 1ª transação do bloco 1 e salva em disco
```

No log do nó aparece, em até 3 s: `Minha cadeia estava INVALIDA (...): refeita pela maioria dos vizinhos`
e, nos outros nós, `Cadeia de Rohan REJEITADA: Bloco 1: Hash inválido`. O painel (`/`) mostra a cadeia do nó ficando inválida e depois íntegra de novo.
Para adulterar com hashes recalculados, pare o nó, edite `ledgers/ledger_<id>.json` e reinicie: o nó revalida ao iniciar e se corrige pela maioria.

---

## 4. Moeda digital e gasto duplo

### Emissão

- **Não há emissão no gênesis.** O bloco 0 é fixo e idêntico em todos os nós (`criarBlocoGenesis`): sem contas, sem tokens.
- **A única fonte de tokens é o cadastro**: cada conta recebe `bonusCadastroTokens = 200` **uma única vez**, na própria transação `CADASTRO`
  registrada no ledger. Como `conferirAutoria` recusa conta já cadastrada, o bônus não se repete.
- A origem reservada `SISTEMA` só é aceita no bloco 0, e a API recusa transações com essa origem.

### Posse e transferência

O modelo é **baseado em contas** (não em UTXO): o saldo de cada conta é o resultado de reaplicar, em ordem, todas as transações do ledger
(`Estado` herda de `map<string, long long>`). Ninguém "grava" um saldo: o saldo é **derivado** do histórico, e por isso também é auditável.

| Operação | Efeito nos saldos |
|---|---|
| `CADASTRO` | `+200` para a conta (uma vez) |
| `TRANSFERENCIA` (`valor > 0`) | `-valor` na origem, `+valor` no destino; recusada se `saldo < valor` |
| `RESERVA` / `RESERVA_ITINERARIO` | debita o preço do passageiro e **guarda o valor na reserva** (custódia) |
| cancelamentos | devolvem (e retêm, conforme as regras) a parte guardada |
| `CONFIRMAR_VIAGEM` | libera a parte guardada ao motorista |

### Como o gasto duplo é impedido

1. **Saldo conferido contra o estado já alterado.** `aplicarTransacoes` roda numa cópia do estado, na ordem do bloco. Duas transações do mesmo bloco que
   gastariam o mesmo dinheiro não passam: a segunda vê o saldo já debitado pela primeira.
2. **Custódia imediata.** O preço da reserva sai do saldo **no momento da reserva**; o dinheiro comprometido não pode ser gasto de novo.
3. **Nonce por conta.** A assinatura cobre um `nonce`, e o ledger recusa nonce repetido da mesma conta. Reenviar uma transação assinada (replay) é rejeitado.
4. **Dois blocos conflitantes não ganham quórum no mesmo índice** (argumento de interseção de quóruns da [Seção 2](#2-consenso-e-disponibilidade)).
   Se dois nós tentam, ao mesmo tempo, aprovar transações que gastam o mesmo saldo em blocos diferentes, só um bloco é confirmado.
5. **Vaga única.** A carona só aceita reserva se `vagasLivres > 0`; a mesma conta não reserva duas vezes a mesma carona.

---

## 5. Pagamento do itinerário

### Reserva atômica e créditos comprometidos

Um itinerário é **uma única transação** `RESERVA_ITINERARIO`, com os ids das caronas no campo `detalhe` (`"C2-0,C5-1"`, de 1 a 5 trechos).
Ela é **tudo ou nada**: `aplicarTransacoes` trabalha numa cópia do estado e só a confirma se **todas** as transações do bloco passarem.
Se algum trecho falhar (sem vaga, saldo insuficiente, trechos que não se conectam, carona que já saiu), **nenhum** é reservado e nenhum token é debitado.

Para cada trecho, o ledger confere: a carona existe e está `ABERTA`; o destino de um trecho é a origem do seguinte; o seguinte sai **depois** da chegada do anterior;
há vaga; o passageiro não é o motorista; e o saldo cobre o preço **acumulado** dos trechos já processados.

Cada trecho vira uma `Reserva` própria (`R<bloco>-<posição>-<n>`) que **guarda o preço** pago e aponta para o itinerário (`I<bloco>-<posição>`).
Os tokens saem do saldo do passageiro e ficam **em custódia** na reserva.

### Liberação aos motoristas ao final da viagem

![Estados de uma reserva: ATIVA, AGUARDANDO_CONFIRMACAO, CONCLUIDA ou CANCELADA](imgs/10_estados_reserva.png)

1. O **motorista** emite `CONCLUIR_CARONA`. O ledger só aceita depois do instante de chegada previsto (`saida` + duração).
   As reservas ativas passam a `AGUARDANDO_CONFIRMACAO` e a carona a `AGUARDANDO_CONFIRMACOES`. **Nenhum token se move ainda.**
2. Cada **passageiro** emite `CONFIRMAR_VIAGEM` para a sua reserva. Só então o valor guardado vai para o motorista (`estado[motorista] += valor`).
3. Quando todas as reservas da carona estão confirmadas, a carona vira `CONCLUIDA`.

Ou seja, **o motorista sozinho não consegue se pagar**: o pagamento exige a confirmação do passageiro, que só é aceita depois da chegada.

### Divisão entre motoristas de empresas diferentes

O ledger é único e as contas são globais: a "empresa" não é atributo da conta. Cada trecho do itinerário é uma `Reserva` com o **preço da sua carona**
e o pagamento vai ao **motorista daquela carona**, seja qual for o nó em que ele se cadastrou. Um itinerário de três trechos (preços 20, 30 e 45, de três motoristas)
gera três reservas com 20, 30 e 45 em custódia, e cada motorista recebe a sua parte quando o passageiro confirma o trecho.

### Consistência com a confirmação atômica da reserva

A reserva (débito + vagas) acontece **no mesmo bloco, na mesma transação**, e o bloco só é gravado com quórum. Ou existe a reserva com o dinheiro em custódia,
ou não existe nenhuma das duas coisas. Não há estado intermediário em que o passageiro pagou sem reservar, ou reservou sem pagar.

Observação: se o motorista **cancelar** uma carona de um itinerário, as reservas ativas dos **outros trechos ainda não iniciados** do mesmo itinerário também
são desfeitas e devolvidas integralmente, para o passageiro não ficar com um itinerário furado.

---

## 6. Regras de cancelamento

As regras são **constantes do consórcio** em `util.hpp`, parte da **validação do ledger**: todo nó roda a mesma versão, senão chegaria a saldos diferentes para o mesmo bloco.
Não é o servidor que recebeu o pedido quem decide: **todos os nós** recalculam o resultado ao validar o bloco.

### Cancelamento pelo passageiro (`CANCELAR_RESERVA`, `CANCELAR_ITINERARIO`)

| Antecedência até a saída | Devolve ao passageiro | Retém (vai ao motorista) |
|---|---|---|
| 24 h ou mais | 100% | 0% |
| de 2 h até 24 h | 80% | 20% |
| menos de 2 h (tardio) | 50% | 50% |
| depois da saída | **não pode cancelar** | |

A divisão é inteira (`valor * percentual / 100`): o arredondamento sobra para o passageiro. A reserva guarda `retido` e `tardio` para consulta.
Cancelar um **trecho solto** de um itinerário é recusado: o itinerário só vale inteiro (`CANCELAR_ITINERARIO` cancela os trechos ainda não iniciados; os já iniciados ficam como estão).

### Cancelamento pelo motorista (`CANCELAR_CARONA`)

Sempre devolve **100%** aos passageiros. Se faltar menos de 2 h para a saída, a carona fica marcada `canceladaTardiamente`.

### Como o sistema decide se foi dentro do prazo

A decisão usa apenas dados que estão no ledger:

```
antecedência = carona.saida - timestamp_do_bloco
```

- `carona.saida` é um instante Unix gravado na criação da carona. O ledger **confere que ele bate com o horário HHMM** informado, no fuso do consórcio
  (Brasília, UTC-3), e que está no futuro (no máximo 1 ano à frente). O motorista não consegue mostrar um horário e valer outro.
- `timestamp_do_bloco` é o "agora" da rede. Quem propõe não escolhe: os votantes recusam blocos com timestamp a mais de 60 s do relógio deles, e o
  timestamp nunca recua em relação ao bloco anterior. Assim o proponente não consegue "voltar no tempo" para fugir da retenção.

O resultado depende só dessas duas informações, então **todos os nós chegam ao mesmo valor retido**.

`GET /api/consorcio/regras` mostra os valores vigentes, para auditoria.

---

## 7. Reputação

### O que é registrado

| Evento | Como é registrado | Vinculado a |
|---|---|---|
| **Avaliação** | transação `AVALIACAO` (`detalhe = idReserva\|nota\|comentário`), assinada | a conta **avaliada** (destino) e a **reserva** concluída |
| **Cancelamento tardio do passageiro** | `Reserva.tardio = true` e `Reserva.retido` | a reserva (passageiro) |
| **Cancelamento tardio do motorista** | `Carona.canceladaTardiamente = true` | a carona (motorista) |

Regras da avaliação, conferidas por **todos os nós**: a reserva precisa estar `CONCLUIDA` (viagem confirmada); só o passageiro e o motorista daquela reserva avaliam;
o avaliado é **sempre o outro participante**; cada conta avalia a mesma reserva **uma única vez**; nota de 1 a 5; comentário de até 80 caracteres;
`valor` precisa ser zero. Como a avaliação exige uma reserva concluída e paga, **não dá para criar contas falsas só para inflar ou derrubar a nota de alguém**.

`GET /api/cliente/usuarios/{conta}/avaliacoes` devolve a média e a lista (pública). `GET /api/cliente/avaliacoes/pendentes` lista o que a conta ainda pode avaliar.

### Se o usuário muda de empresa

O histórico **acompanha a conta, não o nó**. A reputação está no ledger, vinculada à chave pública da conta, e todos os nós têm o mesmo ledger.
Quem passa a usar outro nó (outra empresa) continua com a mesma conta, o mesmo saldo e as mesmas avaliações: basta assinar com a mesma chave.

### O que ainda não está implementado

> **Importante para a apresentação:** o barema cita *ausências no embarque* e *denúncias*. **Não existem transações dedicadas** a elas nesta versão.
> O terminal tem o comando genérico `evento <tipo> <destino|-> [obs]`, que registra no ledger um evento assinado e sem tokens, de tipo livre,
> mas o ledger **não interpreta** esse tipo: ele fica registrado, auditável e atribuído a quem o assinou, sem efeito sobre saldos ou nota.
> Os cancelamentos tardios ficam registrados, mas não entram em uma pontuação agregada.

---

## 8. Identidade e assinatura

### Como cada operação é atribuída a quem a originou

Toda transação tem `origem`, `nonce` e `assinatura`. A assinatura Ed25519 cobre o texto:

```
vaijunto-tx-v1;<tipo>;<origem>;<destino>;<valor>;<detalhe>;<nonce>;     (cada campo como "tamanho:valor;")
```

Para aceitar uma transação, **cada nó** (`conferirAutoria`) exige que: a conta tenha chave pública cadastrada no ledger; o `nonce` ainda não tenha sido usado por ela;
e a assinatura confira com a chave pública **daquela conta**. O servidor que recebeu o pedido confere antes de abrir uma rodada de consenso, e
**todos os nós conferem de novo** ao votar o bloco: ninguém precisa confiar no nó proponente.

### Como as identidades são criadas e onde ficam as chaves

1. O usuário informa **conta e senha** no cliente web ou no terminal.
2. O cliente deriva o par Ed25519: `SHA-512("vaijunto-v1:<conta>:<senha>")` repetido 30 000 vezes; os 32 primeiros bytes são a semente.
   O código do navegador (`clienteWeb.hpp`) e o do terminal (`assinatura.cpp`) são **idênticos** nesse cálculo.
3. O cliente envia ao nó só a **chave pública**, numa transação `CADASTRO` **assinada com a própria chave nova** (prova de posse). O nó a grava no ledger.

| Chave | Onde fica |
|---|---|
| Privada do usuário | **só no cliente**: na memória do terminal; no navegador, em `sessionStorage` (some ao fechar a aba). Nunca vai ao servidor |
| Pública do usuário | no ledger (`CADASTRO`), visível a todos |
| Chaves dos nós | configuração do projeto/Makefile |
| Identidades dos nós | configuração do projeto/Makefile |

O servidor **não guarda senha, não faz login e não tem como assinar por ninguém**. Não existe recuperação de senha.

### O que a assinatura impede

| Ataque | Por que falha |
|---|---|
| Gastar créditos alheios | a transação de transferência de `A` precisa da assinatura de `A` |
| Reservar em nome de outro | idem: `origem` é a conta que assina; o ledger confere com a chave **cadastrada** daquela conta |
| Avaliar se passando por outro passageiro | `AVALIACAO` é assinada pelo avaliador, e o ledger exige que ele seja passageiro ou motorista da reserva |
| Reenviar uma transação já assinada (replay) | o `nonce` fica registrado no ledger; repetir é recusado |
| Trocar o conteúdo de uma transação em trânsito | os campos estão na assinatura; qualquer mudança a invalida |
| Roubar a chave de outro cadastrando o mesmo nome | `CADASTRO` de conta já existente é recusado |
| Nó impostor falando com a rede | requisições entre nós levam assinatura do nó, timestamp (janela de 30 s), nonce anti-replay, e **as respostas também são assinadas** (um voto sem assinatura do nó consultado é descartado) |
| Leitura autenticada em nome de outro | GETs que exigem conta levam assinatura sobre método, caminho, timestamp (±300 s) e conta |

---

## 9. Auditoria

Qualquer participante audita o histórico **sem depender do servidor das empresas envolvidas**, por duas razões: o ledger é público
(`GET /api/consorcio/chain` não exige autenticação) e **toda regra de validação é determinística e está no código**: quem baixa a cadeia a reverifica sozinho.

| Quero auditar | Como |
|---|---|
| **A cadeia inteira** | `GET /api/consorcio/chain` em **qualquer** nó, e compare o `hashTopo` entre nós (`/health`). Reaplicar `cadeiaValida` recalcula todos os hashes, assinaturas e saldos |
| **Um saldo** | `GET /api/consorcio/saldos` (derivado da cadeia) ou o painel. Cada saldo é a soma reproduzível das transações |
| **Um usuário** | no painel, filtre os blocos pela conta; `historico` no terminal; `GET /api/cliente/usuarios/{conta}` (chave pública) e `/avaliacoes` (reputação) |
| **Um itinerário** | filtre pelo id `I<bloco>-<posição>`: a transação `RESERVA_ITINERARIO` mostra todos os trechos; os ids `R<bloco>-<posição>-<n>` seguem os pagamentos (`CONFIRMAR_VIAGEM`) ou devoluções (`CANCELAR_ITINERARIO`) |
| **As regras vigentes** | `GET /api/consorcio/regras` |
| **Quem propôs cada bloco** | campo `proponente` de cada bloco |

O **painel da rede** (`http://<host>:<porta>/`) mostra nós vivos, altura, validade e sincronia entre eles, saldos, tokens em circulação e a cadeia de blocos com
filtro por conta, tipo, id, hash ou número do bloco.

Como o histórico só depende de dados replicados e assinados, **um nó não consegue reescrever o passado sem ser detectado**: seus hashes não batem com o dos demais.

---

## 10. Testes

Há duas suítes, em `testes/`. As duas usam um pequeno verificador próprio (`CHECAR`), sem framework externo.

| Suíte | O que exercita | Arquivo |
|---|---|---|
| **Unidade** | regras do ledger e escolha da cadeia, sem rede nem threads, com assinaturas Ed25519 de verdade. Os blocos são montados à mão, então o teste controla o "relógio" | `testes/teste_ledger.cpp` |
| **Integração** | sobe 5 nós reais em `127.0.0.1:18081` a `18085`, numa pasta temporária, a partir de ledgers gravados em disco | `testes/teste_rede.cpp` |

### Como rodar

A partir da **raiz** do projeto (onde fica o `Makefile` principal):

```bash
make -f testes/Makefile.testes            # roda as duas
make -f testes/Makefile.testes unidade    # só as regras do ledger (rápido, sem rede)
make -f testes/Makefile.testes rede       # só a integração (compila o vaijunto_no se preciso)
make -f testes/Makefile.testes clean      # remove os executáveis de teste
```

O teste de integração precisa das portas 18081 a 18085 livres. Se tudo passar, a pasta temporária (`/tmp/vaijunto_teste_*`) é apagada;
se houver falha, ela é mantida com os logs de cada nó (`no_<id>.log`).

Cada suíte termina com o total de verificações que passaram e retorna código diferente de zero se houver falha.

### Cobertura

| Foco | Unidade | Integração |
|---|---|---|
| **Gasto duplo** | mesmo bloco, blocos consecutivos, replay, valor adulterado, assinatura de outra conta, última vaga, tokens em custódia, blocos concorrentes no mesmo índice | saldo insuficiente (409), replay (401), assinatura de outra conta (401), valor negativo (409), saldos intactos nos 5 nós |
| **Itinerário** | custódia, tudo ou nada, trechos que não se conectam, pagamento após confirmação, conservação dos tokens | custódia nos 5 nós, trecho lotado, cancelamento de trecho avulso ou por terceiro, conclusão antes da chegada |
| **Cancelamento** | 3 dias antes (devolve 100%), 10 h antes (retém 20%), cancelamento pelo motorista | cancelamentos recusados (trecho avulso e terceiro) |
| **Adulteração** | com e sem recálculo de hashes, bloco apagado, gênesis trocado, histórico forjado, cadeia falsa mais longa | adulteração em memória, arquivo corrompido, histórico forjado válido, cadeia falsa mais longa |
| **Falha de nós** | quórum, nó atrasado, partição, bloco órfão | nó atrasado com 0, 2 e 3 outros caídos; 503 sem quórum |
| **Consenso entre nós** | não se aplica | gasto duplo concorrente em dois nós e confirmação com 3 votos |

A seção de **consenso** do teste de integração só roda se uma transação de prova for confirmada. Caso contrário, aparece como `PULADO`:
não conta como falha, mas significa que o consenso **não foi verificado**.

Os testes automatizados não cobrem a retenção de 50% (menos de 2 h) nem a recusa de cancelamento depois da saída.

### Roteiro manual de verificação (cliente de terminal)

```text
# 1) cadastro e saldo: cada conta começa com 200 tokens
> criar ana        > criar bia
> eu

# 2) carona, busca e reserva atômica de itinerário
> usuario bia      > carona Salvador Aracaju 3 50 1400 1700
> usuario ana      > buscar Salvador Aracaju     > reservar-itinerario C<bloco>-<pos> ...

# 3) gasto duplo: a mesma conta com saldo para uma única reserva, enviada por dois nós ao mesmo tempo
> usar 0   > reservar C1-0
> usar 3   > reservar C1-0      (em paralelo: só uma é confirmada)

# 4) falha de nós: pare 2 nós (a rede segue) e depois um 3º (503 sem quórum); religue e acompanhe em "nos"

# 5) adulteração: no console do servidor
> adulterar 1
```

---

## 11. Emulação com Docker em vários computadores

> **Observação:** esta seção descreve uma possibilidade de emulação com Docker e não substitui o procedimento de execução padrão apresentado em [Como rodar](#como-rodar).
> O modelo abaixo precisa ser adaptado à configuração real de contêineres e aos IPs das máquinas antes de ser utilizado.

Cada nó roda em **um contêiner no seu próprio computador**. O contêiner precisa do binário, da configuração de rede correspondente ao ID do nó e de um volume para `ledgers/`. Para usar o console do servidor, o contêiner precisa de **terminal** (`stdin_open` e `tty`). O exemplo é ilustrativo: adapte a inicialização e o fornecimento das identidades à configuração atual do Makefile.

```yaml
# docker-compose.yml (modelo) - na máquina do nó 2 (Rohan), por exemplo
services:
  no:
    build: .
    image: vaijunto-no
    stdin_open: true     # permite "docker attach" e o console do servidor
    tty: true
    ports: ["8083:8083"]
    volumes:
      - ./ledgers:/app/ledgers
    command: ["./vaijunto_no", "2",
              "192.168.0.10:8081", "192.168.0.20:8082", "192.168.0.30:8083",
              "192.168.0.40:8084", "192.168.0.50:8085"]
```

```bash
# 1. em cada computador: IP, firewall e relógio sincronizado
hostname -I
sudo ufw allow 8081/tcp          # a porta do nó dessa máquina
timedatectl status               # relógio sincronizado (blocos com timestamp fora de 60 s são recusados)

# 2. em cada computador, inicie o contêiner configurado para o ID daquele nó
docker compose up --build -d

# 3. confira os vizinhos
curl 192.168.0.20:8082/api/consorcio/vivo
```

Os endereços passados ao nó são **os mesmos cinco, na mesma ordem, em todas as máquinas**.

### Como provocar a interrupção e a adulteração durante a apresentação

| Ação (na máquina do nó) | Efeito |
|---|---|
| `docker compose stop` | queda do nó (parada) |
| `docker compose start` | o nó volta, relê o ledger do volume e se sincroniza pela maioria em até ~3 s |
| `docker kill -s STOP <contêiner>` / `docker kill -s CONT <contêiner>` | o nó trava (não responde) e depois retoma |
| `docker attach <contêiner>` e, no console, `adulterar 1` | **adultera** o bloco 1 do próprio nó (sai do console com `Ctrl+P`, `Ctrl+Q`) |
| `docker compose stop`, editar `ledgers/ledger_<id>.json`, `docker compose start` | adulteração "de fora", inclusive com hashes recalculados |

### Como observar

- `docker compose logs -f`: mostra `inacessivel (timeout)`, `Cadeia de <nó> REJEITADA`, `DIVERGENCIA`, `Bloco N CONFIRMADO [votos x/5]`.
- Console do servidor: `estado` (altura, topo, validade), `peers` (quem está vivo), `pendentes`, `requisicoes`.
- Painel `http://<ip>:<porta>/`: nós vivos, cadeias íntegras e nós em sincronia.
- Uma reserva com 3 ou mais nós caídos responde **503** `sem quorum`; com 1 ou 2 caídos, é confirmada normalmente.

---

## API do cliente

Prefixo `/api/cliente`. Corpos em JSON.

- **Escritas** (`POST`/`DELETE`): cabeçalhos `X-Conta`, `X-Nonce` e `X-Assinatura` (a assinatura cobre a transação que o nó monta a partir da requisição).
  Em `POST /rotas` e `POST /avaliacoes`, nonce e assinatura vão no JSON.
- **Leituras autenticadas** (`GET`): `X-Conta`, `X-Timestamp` (tolerância de 300 s) e `X-Assinatura` sobre método, caminho, timestamp e conta.
- Assinatura ausente ou inválida: **401**. Transação recusada pelas regras: **409**. Sem quórum: **503**/**409**. Espera maior que 60 s: **504**.

| Método e rota | Função |
|---|---|
| `POST /usuarios` | cadastra `{conta, chavePublica, nonce, assinatura}` (público; ganha 200 tokens) |
| `GET /usuarios`, `GET /usuarios/{conta}` | chaves públicas cadastradas (públicas) |
| `GET /usuarios/{conta}/avaliacoes` | média e avaliações recebidas (pública) |
| `GET /eu` | conta, saldo, chave pública e nó |
| `GET /itinerarios?origem=&destino=` | itinerários com até 3 trechos e conexão válida, do mais barato ao mais caro (até 20) |
| `POST /caronas` | oferece um trecho `{de, para, vagas, preco, partida, chegada, saida}` |
| `POST /rotas` | vários trechos seguidos (cada um é uma transação; **não** é atômico) |
| `GET /caronas` | caronas do motorista e seus passageiros |
| `DELETE /caronas/{id}` | motorista cancela e devolve 100% |
| `POST /caronas/{id}/concluir` | motorista solicita a conclusão (após a chegada prevista) |
| `POST /itinerarios` | reserva atômica `{"caronas": ["C2-0","C5-1"]}` (até 5 trechos) |
| `DELETE /itinerarios/{id}` | cancela o itinerário inteiro (`I<bloco>-<pos>`) |
| `GET /passagens` | reservas da conta, com estado, valor guardado e retido |
| `POST /passagens/{idReserva}/confirmar` | passageiro confirma e libera o pagamento |
| `POST /reservas` | transação genérica: `RESERVA` (uma carona), `TRANSFERENCIA` (`valor > 0`) ou evento |
| `GET /reservas` | histórico de transações da conta |
| `DELETE /reservas/{id}` | cancela uma reserva avulsa |
| `GET /avaliacoes/pendentes` | reservas concluídas que a conta ainda pode avaliar |
| `POST /avaliacoes` | `{reserva, avaliado, nota, comentario, nonce, assinatura}` |

Restrições de formato: nomes de conta e de cidade usam só letras, números, `_` e `-` (até 32 caracteres, **sem espaços e sem acentos**);
de 1 a 100 vagas; saída até 1 ano à frente; `partida` e `chegada` em HHMM no mesmo dia e a `saida` precisa bater com a `partida` no fuso UTC-3.

## API entre nós (consórcio)

Prefixo `/api/consorcio`. **Exceto** as rotas de leitura públicas, toda requisição exige `X-Server-Id`, `X-Server-Timestamp`, `X-Server-Nonce` e
`X-Server-Signature`; a resposta volta com `X-Server-Response-Timestamp` e `X-Server-Response-Signature`.

| Método e rota | Acesso | Função |
|---|---|---|
| `GET /health`, `/vivo` | público | nó, altura, hash do topo, validade da cadeia |
| `GET /regras` | público | regras de tempo e cancelamento do consórcio |
| `GET /chain` | público | cadeia completa |
| `GET /saldos` | público | saldos derivados da cadeia |
| `GET /peers` | público | os cinco nós |
| `GET /trechos` | público | caronas abertas com vaga |
| `POST /reservas/prepare` | nó | recebe um bloco e vota |
| `PUT /reservas/{hash}/commit` | nó | confirma o bloco preparado |
| `DELETE /reservas/{hash}` | nó | rollback (409 se já confirmado) |
| `GET /reservas`, `GET /reservas/{hash}/status` | nó | blocos pendentes e confirmados; estado de um bloco |
| `POST /sincronizar` | nó | força a sincronização |
| `POST /adulterar?indice=` | nó | **demonstração**: corrompe um bloco do próprio nó |

---

## Referências

- Gray, J.; Lamport, L. *Consensus on Transaction Commit.* ACM TODS, 31(1), 2006.
- Lamport, L. *Paxos Made Simple.* ACM SIGACT News, 32(4), 2001.
- Nakamoto, S. *Bitcoin: A Peer-to-Peer Electronic Cash System.* 2008.
- Bernstein, D. J.; Duif, N.; Lange, T.; Schwabe, P.; Yang, B.-Y. *High-speed high-security signatures* (Ed25519). 2012.
- Bernstein, D. J. et al. *TweetNaCl: A crypto library in 100 tweets.* 2014.
- NIST. *FIPS 180-4: Secure Hash Standard (SHS).* 2015.
- Tanenbaum, A. S.; Van Steen, M. *Distributed Systems.* 3. ed., 2017.
