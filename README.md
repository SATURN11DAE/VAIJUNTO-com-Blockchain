# VaiJunto — caronas entre empresas sobre um ledger distribuído (blockchain permissionada)

Problema 3 (TEC502) — consórcio de 5 empresas que compartilham caronas e pagamentos sem uma autoridade central.
Implementação **própria** em C++ de um ledger em cadeia de blocos, com consenso por quórum (3/5), moeda digital,
reservas de itinerário atômicas, regras de cancelamento aplicadas pela rede e identidade por assinatura Ed25519.

> Os trechos marcados com `TODO` dependem de arquivos que não estavam entre os que foram enviados para a elaboração
> deste README (Dockerfile, Makefile, arquivos de teste). Preencha antes da entrega.

## Índice (segue o barema)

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
11. [Emulação (Docker) e demonstração](#11-emulação-docker-e-demonstração)
12. [Limitações conhecidas](#12-limitações-conhecidas)

---

## 1. Arquitetura e plataforma

### Nós da rede

A rede tem **5 nós**, um por empresa do consórcio. O mesmo programa (`vaijunto_no`) é executado cinco vezes:

| id | Empresa     | Porta padrão |
|----|-------------|--------------|
| 0  | Eriador     | 8081         |
| 1  | Rhovanion   | 8082         |
| 2  | Rohan       | 8083         |
| 3  | Gondor      | 8084         |
| 4  | Mordor      | 8085         |

Cada empresa **opera o seu próprio nó**. O nó faz três papéis ao mesmo tempo:

- **Servidor da empresa**: expõe a API REST para motoristas e passageiros (`/api/cliente`) e serve o site (`/cliente`) e o painel (`/`).
- **Nó do ledger**: guarda uma cópia completa da cadeia em `ledgers/ledger_<id>.json` e a valida sozinho a cada requisição.
- **Participante do consenso**: fala com os outros quatro nós pela API `/api/consorcio`.

Não há servidor central nem banco de dados externo: o servidor da empresa **é** o nó do ledger, então não existe
um "servidor de aplicação" separado capaz de contradizer o ledger.

```
 Motorista / Passageiro (navegador ou terminal)
        │  assina a transação com a própria chave (Ed25519)
        ▼
 ┌─────────────────────── Nó da empresa (vaijunto_no) ───────────────────────┐
 │  /api/cliente   → confere assinatura, enfileira, espera o consenso         │
 │  agrupador      → junta transações em UM bloco (janela 1 s / máx. 50)      │
 │  consenso       → PREPARE / COMMIT / ROLLBACK com os outros 4 nós           │
 │  ledger local   → ledgers/ledger_<id>.json (cadeia; saldos são recalculados)│
 │  vigia          → a cada 3 s confere a cadeia e sincroniza por maioria      │
 └──────────────┬──────────────────────────────────────────────────────────────┘
                │  /api/consorcio  (nó ↔ nó, HTTP + JSON)
     ┌──────────┼──────────┬──────────┬──────────┐
   Eriador   Rhovanion    Rohan     Gondor     Mordor
```

### Estrutura do código

| Arquivo | Função |
|---|---|
| `source/main.cpp`, `source/protocoloConsorcio.cpp` | Inicialização, consenso, sincronização, vigia e rotas `/api/consorcio` |
| `source/protocoloCliente.cpp` | Rotas `/api/cliente` (autenticação, caronas, reservas, itinerários) |
| `source/util.cpp` | **Regras do ledger**: hash do bloco, gênesis, autoria, caronas, reservas, cancelamentos |
| `source/assinatura.cpp` | Ed25519 (TweetNaCl), derivação de chave por senha, nonce |
| `headers/escolhaDeCadeia.hpp` | Escolha da cadeia por apoio dos vizinhos (função pura) |
| `headers/sha256.hpp` | SHA-256 própria |
| `source/io.cpp` | JSON ↔ ledger, persistência atômica, cliente HTTP entre nós |
| `source/terminalServidor.cpp` | Console interativo do nó |
| `source/terminalCliente.cpp` | Terminal do cliente (`vaijunto_cli`) |
| `headers/clienteWeb.hpp`, `painel.hpp`, `naclWeb.hpp` | Site do cliente, painel do nó e Ed25519 para o navegador |

### Plataforma e tipo de rede

- **Implementação própria**, sem framework de blockchain. Justificativa: o problema exige regras de negócio dentro da validação
  (cancelamento com retenção, reserva atômica de itinerário, pagamento só na conclusão). Em um ledger genérico essas regras
  ficariam em *smart contracts* ou em servidores de aplicação; aqui são parte da **validação do bloco**, executada por todos os nós.
- **Rede permissionada**: os 5 nós são fixos e conhecidos (endereços informados na linha de comando, na mesma ordem em todos).
  Só as empresas do consórcio votam. Justificativa: são organizações identificadas, com relação comercial, que precisam de
  desempenho previsível e de quórum simples; não há necessidade de mineração nem de incentivo econômico (PoW/PoS) de uma rede pública.
- Os usuários **não** são nós: apenas assinam transações e as enviam a qualquer nó.

---

## 2. Consenso e disponibilidade

### Mecanismo

Consenso por **quórum de 3 em 5**, no desenho *prepare / commit / rollback* aplicado a **blocos** (o "id da transação" é o hash do bloco).

1. **Agrupamento.** Transações validadas entram numa fila. O bloco é fechado quando passa `janelaAgrupamentoMs = 1000 ms`
   desde a transação mais antiga ou quando a fila chega a `maximoTransacoesPorBloco = 50`.
2. **Montagem.** O nó que recebeu o pedido (o *proponente*) testa cada transação sobre os saldos já alterados pelas anteriores do lote.
   As inválidas recebem `409` individual e não derrubam as outras. As válidas viram **um** bloco.
3. **PREPARE.** O proponente reserva o índice localmente e faz `POST /api/consorcio/reservas/prepare` nos outros 4 nós **em paralelo**
   (um nó fora do ar custa um timeout, não um por nó). Cada vizinho revalida a **cadeia inteira + o bloco** e confere o timestamp (±60 s do seu relógio).
   Se aceitar, guarda o bloco como pendente e vota `true`.
4. **Decisão.** Com `votos ≥ 3` (o voto do proponente conta): grava localmente e manda `PUT .../commit` aos que aprovaram.
   Sem quórum: manda `DELETE` (rollback) e responde `503` (se houve nó inacessível) ou `409`.
5. **Pendentes expiram** em 10 s (`segundosParaDescartarPendente`), então um proponente que cai no meio não trava ninguém.

### Como os nós concordam sobre a ordem

- O bloco tem `indice` e `hashAnterior`; só há **um bloco pendente por índice** em cada nó (`indiceReservadoPorOutroBloco`).
  Como dois quóruns de 3 em 5 sempre se interceptam em pelo menos um nó, **dois blocos diferentes não conseguem quórum no mesmo índice**.
- Se dois nós propõem ao mesmo tempo, um deles recebe conflito, espera um intervalo diferente em cada nó, **sincroniza** e **remonta o lote**
  (até 3 tentativas). O cliente só recebe `200` depois do COMMIT.

### Quantos nós podem falhar

- **Até 2 nós** (`5 − quórum`). Com 3 nós vivos o quórum de 3 ainda é atingido (proponente + 2).
- Com 3 ou mais nós fora, ninguém consegue confirmar blocos: as escritas respondem `503 sem quorum` e as leituras continuam funcionando.
- O modelo tolera **falha por parada** e **adulteração do histórico local** (seção 3). Não é um protocolo bizantino completo
  (ver [limitações](#12-limitações-conhecidas)).

### Quando um nó volta

- O vigia (`vigiarCadeia`) chama `sincronizarComVizinhos()` **a cada 3 s**; a sincronização também roda antes de cada nova tentativa do consenso.
- Um bloco que o nó não tem só é adotado se, contando com ele, houver quórum (≥ 2 vizinhos já o possuem).
- Como o hash de cada bloco inclui o do anterior, "ter o bloco X" significa ter todo o histórico até ele; um nó atrasado alcança os demais sem tratamento especial.
- O ledger é gravado em arquivo temporário e renomeado (atômico): uma queda no meio da escrita não deixa o arquivo pela metade.

---

## 3. Imutabilidade e adulteração

### Como os registros confirmados ficam protegidos

Quatro camadas independentes:

1. **Encadeamento por hash.** `hash = SHA-256(indice, timestamp, hashAnterior, proponente, todas as transações com assinatura)`.
   Cada campo entra como `<tamanho>:<valor>;`, então nenhum conteúdo consegue imitar a fronteira entre campos.
   Alterar qualquer byte de um bloco muda o hash dele e quebra o elo do seguinte.
2. **Assinatura de cada transação.** A assinatura cobre tipo, origem, destino, valor, detalhe e nonce. Mesmo que o atacante **recalcule os hashes**,
   não consegue alterar o conteúdo de uma transação sem a chave privada do dono da conta.
3. **Revalidação total.** Todo nó refaz a validação **da cadeia inteira** (hashes, elos, assinaturas, nonces e saldos) antes de votar,
   antes de responder leituras e ao sincronizar. Cadeia inválida de vizinho é descartada (`Cadeia de X REJEITADA`).
4. **Escolha por maioria, bloco a bloco** (`escolhaDeCadeia.hpp`). Cobre o ataque que as camadas acima não cobrem: um nó que **apaga uma
   transação e recalcula os hashes** fica com uma cadeia válida de mesmo tamanho. Nesse caso, em cada posição vale a versão com mais nós por trás.
   Troca de um bloco já confirmado exige **mais** vizinhos defendendo outro bloco do que os que concordam com o nó. Empate: mantém o que tem.
   Uma cadeia falsa mais longa não vence (a regra antiga "a mais longa e válida" foi substituída por esta).

O endpoint `DELETE /reservas/<hash>` recusa desfazer bloco já confirmado (`409 ja confirmada: o ledger e imutavel`).

### O que acontece quando um nó adultera o próprio histórico

Demonstração: `adulterar [indice]` no console do nó (ou `POST /api/consorcio/adulterar?indice=N`) soma 1000 ao valor da primeira transação do bloco `N` e grava em disco.

1. O nó adulterado passa a ter `cadeiaValida = false` (`Hash inválido`). O comando `estado` mostra `INVALIDA`.
2. Ele **deixa de votar** (o PREPARE revalida a própria cadeia) e responde `503 minha cadeia esta invalida` aos clientes.
3. Os vizinhos que o consultam **rejeitam** a cadeia dele e registram `Cadeia de <nó> REJEITADA: Bloco N: Hash inválido`.
4. Em até 3 s o vigia dele busca as cadeias dos outros, vê que a própria é inválida e a **refaz pela maioria**:
   `Minha cadeia estava INVALIDA (...): refeita pela maioria dos vizinhos`.
5. Se não houver vizinhos suficientes para refazer, ele volta ao gênesis e tenta de novo na rodada seguinte.
6. Para o caso "adulterou e recalculou os hashes": o log mostra `DIVERGENCIA: meu historico difere da maioria a partir do bloco N. Descartei k bloco(s)`.

---

## 4. Moeda digital e gasto duplo

### Emissão

- Tokens só são criados por transações `MINT` com origem `SISTEMA`, **permitidas apenas no bloco 0** (gênesis). O gênesis é idêntico em todos os nós
  (hash conferido em `cadeiaValida`) e emite 1000 tokens para cada conta de teste (`passageiro1`, `passageiro2`).
- Depois do gênesis, a origem `SISTEMA` é recusada e a API rejeita `SISTEMA` como conta (`conta reservada`).
  Novas contas recebem tokens por **transferência** de contas existentes (no terminal, o comando `dar` funciona como torneira de teste a partir de `passageiro1/2`).

### Posse e transferência

- Modelo de **contas com saldo** (não UTXO). O saldo **não é gravado**: é sempre reconstruído reaplicando os blocos desde o gênesis.
  Assim, saldo, caronas e reservas são consequência exclusiva do ledger.
- Uma transferência é uma transação `TRANSFERENCIA` com `valor > 0`, origem assinada pelo dono. Recusa saldo insuficiente, origem = destino e valor negativo.

### Como o gasto duplo é impedido

- **Aplicação sequencial sobre cópia do estado**: dentro de um bloco, cada transação vê o saldo já debitado pelas anteriores. Se uma falha, o lote todo daquela chamada é descartado.
- **Nonce por conta**: o ledger guarda os nonces já usados; repetir uma transação assinada (replay) é rejeitado (`Nonce repetido`). O nonce faz parte do texto assinado.
- **Um bloco por índice**: duas transações conflitantes enviadas a nós diferentes não conseguem quórum no mesmo índice (seção 2); a segunda é revalidada sobre o novo saldo e falha com `Saldo insuficiente`.
- **Revalidação por todos os nós**: um nó malicioso que incluísse uma transação sem saldo teria o bloco recusado no PREPARE.

---

## 5. Pagamento do itinerário

Os tokens passam por **custódia no próprio ledger** antes de chegar ao motorista:

| Momento | Transação | Efeito |
|---|---|---|
| Publicar carona | `CARONA` | Cria o trecho (de, para, vagas, preço, horários). O id `C<bloco>-<posição>` nasce da posição no ledger |
| Reservar | `RESERVA` ou `RESERVA_ITINERARIO` | **Debita o passageiro** e guarda o preço na reserva (`ATIVA`). O motorista ainda não recebe |
| Concluir | `CONCLUIR_CARONA` (só o motorista) | Libera `reserva.valor` ao motorista; reserva vira `CONCLUIDA`. Só vale depois do **horário de chegada** previsto |
| Cancelar | `CANCELAR_*` | Devolve (total ou parcialmente) conforme a seção 6 |

### Itinerário com vários motoristas e empresas

Um itinerário é uma sequência de até 5 caronas (`maximoTrechosPorReserva`), cada uma com seu motorista e seu preço.
A reserva cria **uma reserva por trecho** (`R<bloco>-<pos>-<n>`), cada uma guardando o preço daquele trecho. Quando cada motorista conclui a **sua** carona, recebe
exatamente o valor do **seu** trecho: o valor é dividido entre motoristas automaticamente, porque a custódia já está separada por trecho.
Como as contas são globais no consórcio, não importa em qual empresa/nó cada motorista está.

A busca (`GET /api/cliente/itinerarios?origem=&destino=`) encontra até 3 trechos encadeados, os mais baratos primeiro; a validação do ledger exige que
cada trecho saia de onde o anterior chegou e **depois** da chegada dele.

### Consistência com a confirmação atômica

`RESERVA_ITINERARIO` é **uma única transação** dentro de **um único bloco**. Ela é aplicada sobre uma cópia do estado: ou **todos** os trechos
são reservados e debitados, ou **nenhum** (qualquer falha — vaga, saldo, conexão impossível — descarta tudo). Como o bloco só é gravado com quórum, a reserva
(confirmação) e o débito (pagamento) são a **mesma operação**: não existe estado em que a vaga está confirmada e o pagamento não.

Se um motorista cancela um trecho, os outros trechos ainda ativos do mesmo itinerário também são desfeitos e os tokens voltam ao passageiro (trechos já concluídos continuam pagos).

---

## 6. Regras de cancelamento

Aplicadas **pelo ledger** (`util.cpp`), e não pelo servidor que recebeu o pedido. Todos os nós chegam ao mesmo resultado porque a decisão depende só de dados que estão no ledger:
a saída da carona e o timestamp do bloco.

**Cancelamento pelo passageiro** (`CANCELAR_RESERVA` / `CANCELAR_ITINERARIO`), conforme a antecedência até a saída:

| Antecedência | Devolve ao passageiro | Retém (vai ao motorista) |
|---|---|---|
| ≥ 24 h | 100% | 0% |
| de 2 h até 24 h | 80% | 20% |
| < 2 h (tardio) | 50% | 50% (reserva marcada `tardio`) |
| depois da saída | não pode cancelar | — |

A divisão é inteira: o arredondamento sobra para o passageiro. Uma reserva que faz parte de um itinerário só pode ser cancelada pelo itinerário inteiro; trechos que já saíram ficam como estão.

**Cancelamento pelo motorista** (`CANCELAR_CARONA`): devolve 100% a todos; se faltar menos de 2 h, a carona fica marcada `canceladaTardiamente`.

### Como o sistema decide se foi dentro do prazo

- O "agora" das regras é o **`timestamp` do bloco**, não o relógio de quem pediu. O proponente usa `max(relógio, timestamp do bloco anterior)`.
- Para que o proponente não escolha o horário a seu favor, quem **vota** confere se o timestamp está a no máximo **60 s do próprio relógio** (os relógios dos nós precisam estar sincronizados — use NTP).
- A saída da carona (`saida`, em segundos Unix) é **conferida contra o horário `HHMM`** no fuso do consórcio (Brasília, UTC-3), então o motorista não consegue mostrar um horário e valer outro.
- As regras acordadas ficam visíveis em `GET /api/consorcio/regras`.

---

## 7. Reputação

> **Estado atual: parcial.** Veja o que existe e o que falta.

**O que existe**

- Avaliações são transações `AVALIACAO` (valor 0) assinadas pelo avaliador: `origem` = quem avalia, `destino` = conta avaliada, `detalhe` = `nota|comentário`.
  Ficam no ledger, atribuídas às contas pela chave. O site (aba *Avaliações*) lista as recebidas, as feitas e a média.
- Cancelamentos tardios ficam registrados **automaticamente** pelo ledger: `reserva.tardio` (passageiro) e `carona.canceladaTardiamente` (motorista).
- O histórico pertence à **conta (chave pública)**, e não à empresa. A empresa é só o nó por onde o usuário entra; o ledger não guarda empresa por usuário.
  Portanto, se o usuário passa a usar outro nó/empresa, **o histórico o acompanha** sem migração, e qualquer nó o mostra.

**O que falta / a decidir antes da apresentação** `TODO`

- Ausência no embarque e denúncia **não têm tipo próprio**: hoje só podem ser registradas como evento genérico (`evento <tipo> <destino> [obs]`, valor 0).
- A nota da avaliação não é validada pelo ledger (faixa 1–5), e não se exige que o avaliador tenha viajado com o avaliado.
- Se for implementar: tipos `AUSENCIA` e `DENUNCIA`, validação de nota e vínculo com uma reserva `CONCLUIDA`.

---

## 8. Identidade e assinatura

- **Algoritmo:** Ed25519 (TweetNaCl em C no nó/terminal; `nacl.js` no navegador, servido em `GET /nacl.js`).
- **Criação da identidade:** o usuário escolhe **conta + senha** (mínimo de 8 caracteres). A chave é derivada **no cliente**:
  `SHA-512("vaijunto-v1:<conta>:<senha>")` repetido 30 000 vezes; os 32 primeiros bytes são a semente do par Ed25519.
  Navegador e terminal usam a **mesma** derivação, então a mesma senha dá a mesma chave nos dois.
- **Cadastro:** transação `CADASTRO`, cujo `detalhe` é a **chave pública** (64 hex), **assinada com a própria chave nova**. O nome é único (segundo cadastro com o mesmo nome é recusado,
  inclusive dois simultâneos).
- **Onde ficam as chaves privadas:** só na memória do navegador/terminal do usuário. **O servidor nunca recebe senha nem chave privada**; guarda apenas a pública no ledger.
- **Toda operação é assinada.** O texto assinado é `vaijunto-tx-v1;` + (tipo, origem, destino, valor, detalhe, nonce), cada campo com seu tamanho (`4:ab12;`), para que conteúdos diferentes nunca gerem o mesmo texto.
  O nó confere a assinatura antes de gastar uma rodada de consenso, e **todos os nós conferem de novo** ao validar o bloco.
- **Leituras autenticadas (GET)** levam `X-Conta`, `X-Timestamp` (±300 s) e `X-Assinatura` sobre `método, alvo, timestamp, conta`.

### O que isso impede

| Ataque | Por que falha |
|---|---|
| Gastar créditos alheios | A origem precisa ter chave cadastrada e a assinatura precisa bater com ela |
| Reservar em nome de outro | `origem` é sempre a conta autenticada; `origem` diferente no corpo → `403`; a assinatura cobre a origem |
| Avaliar se passando por outro | `AVALIACAO` também é assinada pela origem |
| Reaproveitar uma transação assinada | Nonce único por conta, dentro do texto assinado |
| Um nó forjar transações | Os outros nós refazem a verificação e recusam o bloco |
| Ler dados privados sem ser o dono | GETs de usuário exigem assinatura recente |

> As contas de teste `passageiro1` e `passageiro2` usam uma **semente pública** (por isso entram com qualquer senha). Servem só para os testes; em produção o gênesis traria apenas chaves públicas geradas fora do código.

---

## 9. Auditoria

Qualquer participante audita o histórico lendo a **cadeia** de **qualquer nó**, sem login e sem depender do servidor das empresas envolvidas,
porque o próprio ledger contém tudo (e cada nó guarda uma cópia completa):

```bash
# Cadeia completa (blocos, transações, assinaturas) de qualquer nó
curl -s http://<host>:8081/api/consorcio/chain > cadeia.json

# Todas as transações de um usuário
jq '[.[] | .txs[] | select(.origem=="alice" or .destino=="alice")]' cadeia.json

# Tudo o que aconteceu com uma carona ou itinerário (ids nascem de "<bloco>-<posição>")
jq '[.[] as $b | $b.txs | to_entries[] | select(.value.destino=="C2-0" or (.value.detalhe|tostring|contains("C2-0")))
     | {bloco:$b.indice, pos:.key, tx:.value}]' cadeia.json

# Saldos, chaves públicas e regras segundo aquele nó
curl -s http://<host>:8081/api/consorcio/saldos
curl -s http://<host>:8081/api/cliente/usuarios
curl -s http://<host>:8081/api/consorcio/regras
```

- **Verificar sem confiar:** como cada transação é assinada, qualquer auditor refaz os hashes (SHA-256), confere as assinaturas Ed25519 com as chaves de `CADASTRO` e **reaplica os blocos**
  para chegar ao mesmo saldo e ao mesmo estado de cada reserva. É exatamente o que `cadeiaValida` faz.
- **Itinerário:** o id `I<bloco>-<pos>` aponta para a transação `RESERVA_ITINERARIO` e, a partir dela, para as reservas `R<bloco>-<pos>-<n>` de cada trecho; as transações
  `CONCLUIR_CARONA` e `CANCELAR_*` seguintes mostram quem recebeu e quanto foi devolvido.
- **Console do nó** (`terminalServidor`): `estado`, `cadeia [n]`, `bloco <indice>`, `saldos`, `usuarios`, `pendentes`, `requisicoes`, `peers`.
- **Comparar nós:** `GET /api/consorcio/vivo` mostra altura, hash do topo e validade; hashes de topo iguais indicam históricos idênticos.

---

## 10. Testes

O núcleo das regras (`util.cpp`) é testado **sem rede e sem criptografia real**: `headers/teste_comum.hpp` fornece as peças comuns (assinatura simulada `"ok"`,
criação de transações, instantes de tempo fixos em janeiro/2030) e `source/stub_assinatura.cpp` substitui o módulo de assinatura. A escolha de cadeia (`escolhaDeCadeia.hpp`)
é uma função pura, testável isoladamente.

| Foco | O que o teste deve verificar | Arquivo |
|---|---|---|
| Gasto duplo | Duas reservas/transferências com o mesmo saldo: a segunda falha; nonce repetido é recusado | `TODO` |
| Pagamento do itinerário | Reserva debita; conclusão paga cada motorista no seu trecho; itinerário é tudo-ou-nada; cancelamento do motorista desfaz os demais trechos | `TODO` |
| Cancelamento | 100% / 80% / 50% nos limites de 24 h e 2 h; recusa após a saída | `TODO` |
| Adulteração de histórico | Bloco alterado → `Hash inválido`; hashes recalculados com uma transação removida → corrigido pela maioria | `TODO` (`teste_escolha_de_cadeia.cpp`) |
| Falha de nós | Com 1 e 2 nós fora o consenso continua; com 3 fora responde `503`; nó que volta sincroniza | `TODO` (manual, ver seção 11) |

**Como executar** `TODO` *(ajuste aos comandos reais do projeto)*:

```bash
# exemplo — substitua pelo Makefile/CMake do projeto
make test
# ou, para um teste isolado:
g++ -std=c++17 -Iheaders -Ibibliotecas source/util.cpp source/stub_assinatura.cpp teste_regras.cpp -o teste_regras && ./teste_regras
```

Saída esperada: linhas `[ok]` e, se algo falhar, `[FALHA] <nome> -> <detalhe>`.

Testes de integração (nós reais) estão descritos na seção 11 e podem ser feitos pelo terminal do cliente (`vaijunto_cli`).

---

## 11. Emulação (Docker) e demonstração

### Compilação `TODO`

Dependências: compilador C++17, `httplib.h`, `json.hpp` (nlohmann), `tweetnacl.c/.h` (em `bibliotecas/`), pthreads.

```bash
# exemplo — substitua pelo Makefile/CMake real
make            # gera vaijunto_no e vaijunto_cli
```

### Execução manual (sem Docker)

Os **mesmos 5 endereços, na mesma ordem, em todos os nós**:

```bash
./vaijunto_no <id 0-4> <end0> <end1> <end2> <end3> <end4>
./vaijunto_no 0 127.0.0.1:8081 127.0.0.1:8082 127.0.0.1:8083 127.0.0.1:8084 127.0.0.1:8085
```

### Contêineres em computadores distintos do laboratório `TODO`

Cada empresa roda em **um contêiner**, em uma **máquina diferente** do laboratório. Cada máquina executa o contêiner com o seu `id` e recebe os 5 `IP:porta` na mesma ordem.
O diretório `ledgers/` deve ser um **volume**, para o nó manter o ledger ao ser reiniciado.

```bash
# exemplo — ajuste imagem, IPs e portas ao laboratório
# Máquina do nó 2 (Rohan):
docker run -d --name vaijunto_2 -p 8083:8083 -v $PWD/ledgers:/app/ledgers -it vaijunto \
  ./vaijunto_no 2 IP0:8081 IP1:8082 IP2:8083 IP3:8084 IP4:8085
```

- Os relógios das máquinas devem estar sincronizados (NTP): os votantes recusam blocos com timestamp a mais de 60 s do próprio relógio.
- O console do servidor (`ajuda`) só funciona com terminal interativo (`-it`).
- Painel do nó: `http://<ip>:<porta>/` · Site do cliente: `http://<ip>:<porta>/cliente`.
- Terminal do cliente: `./vaijunto_cli <end0> ... <end4>` (comandos `criar`, `usuario`, `buscar`, `reservar-itinerario`, `concluir`, `nos`, `usar <0-4>`; digite `ajuda`).

### Roteiro de demonstração

**1. Interromper um nó (falha por parada)**

```bash
docker stop vaijunto_2            # derruba Rohan
# no terminal do cliente: criar conta, reservar, transferir → continua funcionando (4/5 vivos)
docker stop vaijunto_3            # 3/5 vivos: ainda confirma
docker stop vaijunto_4            # 2/5 vivos: escrita responde 503 "sem quorum"
docker start vaijunto_2 vaijunto_3 vaijunto_4   # voltam e sincronizam em até 3 s
# conferir: comando "nos" no vaijunto_cli, ou "peers" no console do servidor
```

**2. Adulterar o histórico de um nó**

```bash
# console do nó:               > adulterar 1
# ou via API:                  curl -X POST "http://<ip-do-nó>:<porta>/api/consorcio/adulterar?indice=1"
# ou no terminal do cliente:   > usar 3   > adulterar 1
```

Acompanhe o log: o nó mostra `ADULTERACAO`/`INVALIDA`, os vizinhos mostram `Cadeia de <nó> REJEITADA`, e em até 3 s o nó volta a ficar `VALIDA` (`estado`) com o histórico da maioria.

**3. Fluxo funcional:** `criar motorista1` → `carona A B 3 40 0800 1100` → `criar passageiro` → `dar passageiro 200` → `buscar A C` → `reservar-itinerario C2-0 C2-1`
→ `cancelar-itinerario I<bloco>-<pos>` (ver devolução/retenção) ou, com a viagem concluída, `concluir <id>` (ver pagamento a cada motorista).

---

## 12. Limitações conhecidas

- **Consenso não é bizantino completo:** o quórum 3/5 e a validação total protegem contra nós parados e contra histórico adulterado, mas não há tolerância formal a 2 nós coordenados mentindo ao mesmo tempo.
- **Conclusão da viagem** é declarada pelo motorista (após o horário de chegada); não há confirmação do passageiro nem disputa.
- **Publicar uma rota** (`POST /api/cliente/rotas`) envia vários trechos juntos, mas **não é atômico** (a resposta informa o resultado de cada um). A reserva de itinerário **é** atômica.
- **Reputação** incompleta (seção 7): ausência e denúncia sem tipo próprio; nota sem validação.
- As rotas legadas `PUT /api/consorcio/reservas/<id>/cancel` e `/cancel-motorista` respondem `501`: o cancelamento é feito por transações no ledger.
- Contas de teste do gênesis têm chave derivada de semente pública.
- Cada requisição revalida a cadeia inteira (custo cresce com o tamanho do ledger; as assinaturas já verificadas ficam em cache).
