#pragma once

// FRONTEND WEB DO CLIENTE (motoristas e passageiros) - servido em GET /cliente
//
// Usa só as rotas que já existem:
//   /api/cliente/eu, /itinerarios, /caronas, /rotas, /passagens, /reservas   (assinatura Ed25519: X-Conta + X-Timestamp/X-Nonce + X-Assinatura)
//   /api/consorcio/trechos, /chain, /peers                                   (sem autenticação)
// Os horários continuam sendo inteiros no formato HHMM (800 = 08:00), como no terminal do cliente.
//
// LOGIN: o usuário só informa conta e senha. O navegador deriva o par de chaves Ed25519 a partir
// delas (hash iterado + fromSeed), então a chave privada nunca é digitada, mostrada nem enviada.
// A senha também nunca sai do navegador: o servidor só vê a chave pública (no ledger) e as assinaturas.

inline const char *const CLIENTE_HTML = R"HTML(<!doctype html>
<html lang="pt-BR">
  <head>
    <meta charset="UTF-8" />
    <meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover" />
    <title>VaiJunto · Caronas</title>
    <style>
      /* =====================================================
       VAIJUNTO – mesmo visual do cliente "Skyrim · The Ride Scrolls"
       Índice: 1 base · 2 botões e campos · 3 login · 4 app e painel
               5 cartões · 6 mapa e controles · 7 responsivo
       ===================================================== */

      /* ---------- 1. Variáveis e base ---------- */
      :root {
        --bg: #07090b;
        --panel: rgba(10, 12, 15, 0.92);
        --line: #8a8d91;
        --hi: #fff;
        --txt: #d3d5d8;
        --mut: #8a8d91;
        --ok: #7be07b;
        --erro: #ff7878;
        --aviso: #ffb347;
        --yel: #f2e46b;
        color-scheme: dark;
        --fonte: 'Futura Condensed', 'Futura', 'Oswald', 'Arial Narrow', sans-serif;
      }
      *,
      *::before,
      *::after {
        box-sizing: border-box;
      }
      * {
        margin: 0;
        padding: 0;
      }
      [hidden] {
        display: none !important;
      }
      html {
        height: 100%;
        padding-top: env(safe-area-inset-top, 0px);
        padding-bottom: env(safe-area-inset-bottom, 0px);
        scroll-padding-top: env(safe-area-inset-top, 0px);
      }
      body {
        height: 100%;
        background: var(--bg);
        color: var(--txt);
        font-family: var(--fonte);
        letter-spacing: 0.04em;
        font-size: 17px;
        overflow: hidden;
      }
      h1,
      h2,
      h3,
      .num {
        font-weight: 400;
        color: #fff;
      }
      a {
        color: var(--mut);
      }
      button,
      input,
      select {
        font: inherit;
        letter-spacing: inherit;
        color: inherit;
      }

      /* ---------- 2. Botões e campos (formato angular) ---------- */
      .btn,
      .abas button,
      .fld {
        --c: var(--line);
        position: relative;
        isolation: isolate;
        display: flex;
        align-items: center;
        justify-content: center;
        width: 100%;
        height: 38px;
        margin: 0 0 10px;
        padding: 0 24px;
        border: 0;
        background: var(--c);
        cursor: pointer;
        font-size: 19px;
        text-transform: uppercase;
        color: var(--txt);
        clip-path: polygon(19px 0, calc(100% - 19px) 0, 100% 50%, calc(100% - 19px) 100%, 19px 100%, 0 50%);
      }
      /* "miolo" escuro (a borda aparece pela diferença de 2px) */
      .btn::before,
      .abas button::before,
      .fld::before {
        content: '';
        position: absolute;
        inset: 2px;
        z-index: -1;
        background: #0b0d10;
        transition: background 0.15s;
        clip-path: polygon(18px 0, calc(100% - 18px) 0, 100% 50%, calc(100% - 18px) 100%, 18px 100%, 0 50%);
      }
      .btn:hover,
      .btn:focus-visible,
      .abas button:hover,
      .abas button.ativa,
      .btn.forte {
        --c: var(--hi);
        color: var(--hi);
        outline: 0;
      }
      .btn:hover::before,
      .btn:focus-visible::before,
      .abas button:hover::before {
        background: #1a1d21;
      }
      .btn.perigo {
        --c: var(--erro);
        color: var(--erro);
      }
      .btn.leve {
        --c: #4b4f55;
      }
      .btn:disabled {
        opacity: 0.5;
        cursor: wait;
      }
      .btn.sm {
        height: 30px;
        font-size: 16px;
        margin: 0;
        padding: 0;
      }

      /* Campo de texto com o mesmo formato do botão */
      .fld {
        cursor: text;
        justify-content: flex-start;
        padding: 0;
        text-transform: none;
      }
      .fld span {
        flex: none;
        width: 130px;
        padding-left: 26px;
        color: var(--mut);
        font-size: 16px;
        white-space: nowrap;
        text-transform: uppercase;
      }
      .fld span::after {
        content: ':';
      }
      .fld input {
        flex: 1;
        min-width: 0;
        width: auto;
        height: 100%;
        margin: 0;
        padding: 0 22px 0 0;
        background: none;
        border: 0;
        outline: 0;
        color: var(--hi);
        font-size: 19px;
        text-transform: none;
      }
      .fld input::placeholder {
        color: #4b4f55;
      }
      .fld:focus-within {
        --c: var(--hi);
      }
      select {
        background: #0b0d10;
        border: 1px solid var(--line);
        padding: 3px 6px;
      }

      .acoes {
        display: flex;
        flex-direction: column;
        margin: 6px 0 4px;
      }
      .dica {
        color: var(--mut);
        font-size: 15px;
        line-height: 1.4;
        margin-bottom: 10px;
      }

      /* ---------- 3. Tela de login ---------- */
      #tela-login {
        position: fixed;
        inset: 0;
        display: grid;
        place-items: center;
        overflow: auto;
        background:
          linear-gradient(rgba(5, 7, 10, 0.4), rgba(5, 7, 10, 0.7)),
          url(/imagens/login-bg) center/cover no-repeat var(--bg);
      }
      .lbox {
        width: min(360px, 92vw);
        padding: 24px 0;
      }
      .lbox h1 {
        text-align: center;
        font-size: 54px;
        letter-spacing: 0.25em;
        color: #fff;
      }
      .lbox h2 {
        margin: 0 0 34px;
        text-align: center;
        font-size: 18px;
        letter-spacing: 0.5em;
        color: #fff;
        text-transform: none;
      }
      .lbox .dica {
        text-align: center;
        font-size: 14px;
      }

      /* ---------- 4. Layout do app e painel lateral ---------- */
      #tela-app {
        position: fixed;
        inset: env(safe-area-inset-top, 0px) 0 env(safe-area-inset-bottom, 0px) 0;
        display: grid;
        grid-template-columns: 380px 1fr;
      }
      #side {
        z-index: 2;
        display: flex;
        flex-direction: column;
        min-height: 0;
        padding: 20px 15px 14px;
        background: var(--panel);
        border-right: 1px solid #22262b;
      }
      #side h1 {
        display: flex;
        justify-content: space-between;
        align-items: baseline;
        margin: 0 0 4px;
        font-size: 28px;
        color: #fff;
      }
      #side h1 a {
        font-size: 14px;
        color: var(--mut);
        cursor: pointer;
        text-decoration: underline;
      }
      .saldo {
        color: var(--mut);
        font-size: 16px;
      }
      .saldo .num {
        font-size: 24px;
        color: var(--yel);
      }
      .abas {
        display: flex;
        flex-wrap: wrap;
        gap: 8px;
        margin: 12px 0 16px;
      }
      .abas button {
        width: auto;
        flex: 1 1 auto;
        height: 30px;
        margin: 0;
        padding: 0 12px;
        font-size: 16px;
      }
      .scroll {
        flex: 1;
        min-height: 0;
        padding: 2px 2px 6px;
        overflow-x: hidden;
        overflow-y: auto;
      }
      h2 {
        margin: 6px 0 8px;
        font-size: 16px;
        color: var(--mut);
        text-transform: uppercase;
      }
      .vazio {
        color: var(--mut);
        font-size: 15px;
        margin: 8px 0;
      }
      .separador {
        height: 1px;
        background: #22262b;
        margin: 14px 0;
      }

      /* mensagens: no login ficam sob o formulário, no app no rodapé do painel */
      #aviso {
        min-height: 24px;
        margin-top: 14px;
        text-align: center;
        color: var(--yel);
        font-size: 18px;
      }
      #aviso[hidden] {
        display: block !important;
        visibility: hidden;
      }
      #aviso.erro {
        color: var(--erro);
      }
      #aviso.ok {
        color: var(--ok);
      }
      #aviso.espera {
        color: var(--yel);
      }
      #side #aviso {
        min-height: 22px;
        margin: 0;
        padding-top: 6px;
        text-align: left;
        font-size: 16px;
      }

      /* Painel escondido (botão ☰) */
      #tela-app.oculto {
        grid-template-columns: 1fr;
      }
      #tela-app.oculto #side {
        display: none;
      }

      /* ---------- 5. Cartões e cores de status ---------- */
      .cartao {
        margin-bottom: 8px;
        padding: 8px 10px;
        background: rgba(0, 0, 0, 0.6);
        border: 1px solid rgba(255, 255, 255, 0.12);
        font-size: 15px;
      }
      .cartao:has(.selo.ABERTA),
      .cartao:has(.selo.ATIVA) {
        border-color: rgba(123, 224, 123, 0.4);
      }
      .cartao:has(.selo.CANCELADA) {
        border-color: rgba(255, 120, 120, 0.4);
      }
      .cartao .cab {
        display: flex;
        justify-content: space-between;
        align-items: baseline;
        color: #fff;
        margin-bottom: 4px;
      }
      .cartao .cab h3 {
        font-size: 16px;
      }
      .cartao .preco {
        color: var(--yel);
        font-size: 20px;
      }
      .cartao .preco small {
        font-size: 13px;
        color: var(--mut);
      }
      .cartao .acoes {
        flex-direction: row;
        gap: 8px;
        margin: 8px 0 0;
      }
      .cartao .acoes .btn {
        flex: 1;
        width: auto;
        height: 30px;
        margin: 0;
        padding: 0 8px;
        font-size: 15px;
      }
      .trecho {
        display: flex;
        flex-wrap: wrap;
        justify-content: space-between;
        gap: 2px 8px;
        padding: 5px 0;
        border-top: 1px solid rgba(255, 255, 255, 0.08);
      }
      .trecho:first-of-type {
        border-top: 0;
      }
      .trecho .rota {
        color: #fff;
        font-size: 17px;
      }
      .trecho .rota i {
        margin: 0 6px;
        color: var(--mut);
        font-style: normal;
      }
      .trecho .meta {
        color: #b9bcc0;
        font-size: 14px;
        flex-basis: 100%;
        order: 3;
      }
      .trecho .val {
        color: var(--yel);
      }
      .conexao {
        color: var(--aviso);
        font-size: 14px;
        padding: 3px 0;
      }
      .selo {
        font-size: 13px;
        padding: 1px 8px;
        border: 1px solid var(--line);
      }
      .selo.ABERTA,
      .selo.ATIVA {
        color: var(--ok);
        border-color: var(--ok);
      }
      .selo.CONCLUIDA {
        color: var(--yel);
        border-color: var(--yel);
      }
      .selo.CANCELADA {
        color: var(--erro);
        border-color: var(--erro);
      }
      .trechoForm {
        margin-bottom: 10px;
        padding: 8px 10px;
        background: rgba(0, 0, 0, 0.5);
        border: 1px solid rgba(255, 255, 255, 0.12);
      }
      .trechoForm .topoForm {
        display: flex;
        justify-content: space-between;
        align-items: center;
        margin-bottom: 8px;
        color: var(--mut);
        text-transform: uppercase;
      }
      .trechoForm .topoForm .btn {
        width: auto;
        height: 26px;
        margin: 0;
        padding: 0 16px;
        font-size: 14px;
      }
      .mov {
        display: flex;
        flex-wrap: wrap;
        justify-content: space-between;
        gap: 2px 8px;
        padding: 6px 0;
        border-bottom: 1px solid rgba(255, 255, 255, 0.08);
        font-size: 15px;
      }
      .mov .d {
        color: var(--mut);
        flex-basis: 100%;
        font-size: 14px;
      }
      .mov .v.mais {
        color: var(--ok);
      }
      .mov .v.menos {
        color: var(--erro);
      }
      .nota {
        color: var(--yel);
        font-size: 18px;
        letter-spacing: 0.1em;
        white-space: nowrap;
      }
      .resumoNota {
        display: flex;
        align-items: baseline;
        gap: 10px;
        margin-bottom: 10px;
      }
      .resumoNota .num {
        font-size: 30px;
        color: var(--yel);
      }

      /* ---------- 6. Mapa e controles ---------- */
      #mapa {
        position: relative;
        min-width: 0;
        background: #10151a;
        overflow: hidden;
        touch-action: none;
      }
      #mapa-svg {
        display: block;
        width: 100%;
        height: 100%;
        cursor: grab;
        user-select: none;
      }
      #mapa-svg:active {
        cursor: grabbing;
      }
      .rot {
        fill: #e6e6e6;
        paint-order: stroke;
        stroke: #000;
        stroke-width: 3.5px;
        text-anchor: middle;
        font-size: 15px;
        font-family: var(--fonte);
        pointer-events: none;
      }
      #tip {
        position: absolute;
        padding: 3px 10px;
        background: rgba(0, 0, 0, 0.85);
        border: 1px solid #fff;
        color: #fff;
        font-size: 16px;
        white-space: nowrap;
        transform: translate(12px, -34px);
        pointer-events: none;
        z-index: 4;
      }
      #reinos {
        position: absolute;
        top: 12px;
        left: 64px;
        right: 64px;
        z-index: 2;
        display: flex;
        gap: 6px;
        flex-wrap: wrap;
        justify-content: center;
      }
      #reinos .btn {
        width: auto;
        height: 30px;
        margin: 0;
        padding: 0 18px;
        font-size: 15px;
      }
      #reinos .btn.on {
        --c: #fff;
        color: #fff;
      }
      #reinos .pt {
        display: inline-block;
        width: 11px;
        height: 11px;
        margin-right: 8px;
        border-radius: 50%;
        border: 1px solid #000;
      }
      .tgl {
        position: absolute;
        left: 12px;
        top: 12px;
        z-index: 3;
      }
      .tgl .btn {
        width: 44px;
      }
      .cost {
        position: absolute;
        right: 12px;
        top: 12px;
        z-index: 3;
        display: flex;
        flex-direction: column;
        gap: 6px;
      }
      .cost .btn {
        width: 44px;
      }
      .leg {
        position: absolute;
        left: 12px;
        bottom: 12px;
        padding: 8px 12px;
        background: rgba(0, 0, 0, 0.7);
        color: var(--txt);
        font-size: 14px;
        line-height: 1.7;
      }
      .leg i {
        display: inline-block;
        width: 10px;
        height: 10px;
        margin-right: 6px;
        border-radius: 50%;
      }
      .atalhos {
        position: absolute;
        right: 12px;
        z-index: 3;
        display: flex;
        flex-wrap: wrap;
        gap: 4px 12px;
        align-items: center;
        max-width: calc(100% - 24px);
        padding: 8px 12px;
        background: rgba(0, 0, 0, 0.7);
        color: var(--mut);
        font-size: 14px;
      }
      #tela-login .atalhos {
        top: 12px;
      }
      #mapa .atalhos {
        bottom: 12px;
      }
      #no-nome:empty {
        display: none;
      }

      .modal-fundo{position:fixed;inset:0;z-index:20;display:grid;place-items:center;padding:18px;background:rgba(0,0,0,.82)}
      .modal-painel{width:min(560px,100%);max-height:min(82vh,720px);overflow-y:auto;padding:20px;background:#0b0d10;border:1px solid var(--line);box-shadow:0 18px 60px #000}
      .modal-cab{display:flex;align-items:center;justify-content:space-between;gap:12px;margin-bottom:16px}
      .modal-cab h2{color:#fff;font-size:22px}
      .modal-passageiro{display:flex;justify-content:space-between;align-items:center;gap:12px;padding:10px 0;border-top:1px solid #292d32}
      .modal-passageiro .btn{width:auto;min-width:155px;margin:0;padding:0 12px;font-size:14px}
      .nota-inline{color:var(--yel);white-space:nowrap;font-size:14px}
      /* ---------- 7. Responsivo / acessibilidade ---------- */
      @media (max-width: 820px) {
        #tela-app {
          grid-template-columns: 1fr;
          grid-template-rows: 42vh 1fr;
        } /* mapa em cima, painel embaixo */
        #tela-app.oculto {
          grid-template-rows: 1fr;
        }
        #mapa {
          order: -1;
        }
        #side {
          border-right: 0;
          border-top: 1px solid #22262b;
        }
        .leg {
          display: none;
        }
      }
      @media (prefers-reduced-motion: reduce) {
        * {
          transition: none !important;
        }
      }
    </style>
  </head>
  <body>
    <!-- Entrada -->
    <section id="tela-login">
      <div class="atalhos" id="atalhos">
        <span id="no-nome"></span>
        <a href="/">Painel do servidor</a>
        <select id="trocar-no" aria-label="Trocar de servidor" hidden></select>
      </div>

      <div class="lbox" id="lbox">
        <h1>VAIJUNTO</h1>
        <h2>CARONAS ENTRE REINOS</h2>
        <label class="fld">
          <span>Conta</span>
          <input id="login-conta" autocomplete="username" placeholder="ex.: maria" maxlength="32" />
        </label>
        <label class="fld">
          <span>Senha</span>
          <input id="login-senha" type="password" autocomplete="current-password" maxlength="128" />
        </label>
        <label class="fld" id="rotulo-confirmar" hidden>
          <span>Repita a senha</span>
          <input id="login-confirmar" type="password" autocomplete="new-password" maxlength="128" />
        </label>
        <div class="acoes">
          <button class="btn forte" id="btn-entrar">Entrar</button>
          <button class="btn" id="btn-criar">Criar conta nova</button>
        </div>
        <div id="aviso" hidden></div>
      </div>
    </section>

    <!-- App -->
    <section id="tela-app" hidden>
      <aside id="side">
        <h1>
          <span id="app-conta">—</span>
          <a id="btn-sair" role="button" tabindex="0">sair</a>
        </h1>
        <p class="saldo">
          SALDO
          <span class="num" id="app-saldo">—</span>
          tokens
        </p>
        <nav class="abas" id="abas">
          <button data-aba="buscar" class="ativa">Buscar viagem</button>
          <button data-aba="oferecer">Oferecer carona</button>
          <button data-aba="caronas">Minhas caronas</button>
          <button data-aba="passagens">Minhas passagens</button>
          <button data-aba="extrato">Extrato</button>
          <button data-aba="avaliacoes">Avaliações</button>
        </nav>

        <div class="scroll" id="conteudo">
          <div class="aba" id="aba-buscar">
            <h2>Para onde você vai?</h2>
            <label class="fld">
              <span>Saindo de</span>
              <input id="busca-origem" list="lista-cidades" maxlength="32" />
            </label>
            <label class="fld">
              <span>Indo para</span>
              <input id="busca-destino" list="lista-cidades" maxlength="32" />
            </label>
            <datalist id="lista-cidades"></datalist>
            <div class="acoes"><button class="btn forte" id="btn-buscar">Buscar</button></div>
            <div class="separador"></div>
            <div id="resultado-busca"></div>
            <h2>Caronas abertas agora</h2>
            <div id="abertas"></div>
          </div>

          <div class="aba" id="aba-oferecer" hidden>
            <h2>Oferecer carona</h2>
            <div class="linha">
              <label class="fld">
                <span>Data da viagem</span>
                <input id="data-viagem" type="date" />
              </label>
            </div>
            <div id="form-trechos"></div>
            <div class="acoes">
              <button class="btn leve" id="btn-add-trecho">+ Adicionar trecho</button>
              <button class="btn forte" id="btn-publicar">Publicar</button>
            </div>
          </div>

          <div class="aba" id="aba-caronas" hidden>
            <h2>Caronas que eu ofereço</h2>
            <div id="minhas-caronas"></div>
          </div>

          <div class="aba" id="aba-passagens" hidden>
            <h2>Minhas passagens</h2>
            <div id="minhas-passagens"></div>
          </div>

          <div class="aba" id="aba-extrato" hidden>
            <h2>Enviar tokens</h2>
            <label class="fld">
              <span>Para a conta</span>
              <input id="env-destino" maxlength="32" />
            </label>
            <label class="fld">
              <span>Quantidade</span>
              <input id="env-valor" type="number" min="1" step="1" />
            </label>
            <label class="fld">
              <span>Observação</span>
              <input id="env-detalhe" maxlength="60" />
            </label>
            <div class="acoes"><button class="btn forte" id="btn-enviar">Enviar</button></div>
            <div class="separador"></div>
            <h2>Movimentações</h2>
            <div id="extrato"></div>
          </div>

          <div class="aba" id="aba-avaliacoes" hidden>
            <h2>Avaliar uma viagem concluída</h2>
            <label class="fld">
              <span>Viagem disponível para avaliação</span>
              <select id="av-reserva">
                <option value="">Carregando viagens…</option>
              </select>
            </label>
            <label class="fld">
              <span>Conta avaliada</span>
              <input id="av-conta" maxlength="32" readonly />
            </label>
            <label class="fld">
              <span>Nota (1 a 5)</span>
              <input id="av-nota" type="number" min="1" max="5" step="1" value="5" />
            </label>
            <label class="fld">
              <span>Comentário</span>
              <input id="av-comentario" maxlength="80" placeholder="opcional" />
            </label>
            <div class="acoes"><button class="btn forte" id="btn-avaliar">Avaliar</button></div>
            <div class="separador"></div>
            <h2>Minha nota</h2>
            <div id="resumo-avaliacoes"></div>
            <h2>Recebidas</h2>
            <div id="avaliacoes-recebidas"></div>
            <h2>Feitas por mim</h2>
            <div id="avaliacoes-feitas"></div>
          </div>
        </div>
      </aside>

      <div id="mapa">
        <svg id="mapa-svg" viewBox="0 0 800 560" preserveAspectRatio="xMidYMid meet"></svg>
        <div id="tip" hidden></div>
        <div id="reinos"></div>

        <div class="tgl">
          <button class="btn sm" id="tg" aria-label="Esconder painel" title="Esconder/mostrar painel">☰</button>
        </div>
        <div class="cost">
          <button class="btn sm" id="zi" aria-label="Aproximar">+</button>
          <button class="btn sm" id="zo" aria-label="Afastar">−</button>
        </div>

        <div class="leg">
          <i style="background: #7be07b"></i>
          origem
          <i style="background: #ff7878; margin-left: 10px"></i>
          destino
          <i style="background: #f2e46b; margin-left: 10px"></i>
          tem carona
        </div>
      </div>
    </section>

    <div id="modal-trecho" class="modal-fundo" hidden role="dialog" aria-modal="true" aria-labelledby="modal-titulo">
      <section class="modal-painel">
        <div class="modal-cab"><h2 id="modal-titulo">Detalhes do trecho</h2><button class="btn sm leve" id="fechar-modal">Fechar</button></div>
        <div id="modal-detalhes"></div>
      </section>
    </div>
    <script src="/nacl.js"></script>
    <script>
      const $ = (id) => document.getElementById(id);
      const esc = (s) =>
        String(s ?? '').replace(
          /[&<>"']/g,
          (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' })[c],
        );
      const NOME_VALIDO = /^[A-Za-z0-9_-]{1,32}$/;
      const TAMANHO_MINIMO_SENHA = 8;

      let sessao = null; // { conta, privada }  (privada = chave Ed25519 em hex, 128 caracteres)
      let reservaPendenteParaSelecionar = '';
      let temporizadorAviso = null;
      let temporizadorSaldo = null;

      // ---------- util ----------
      function aviso(texto, tipo = '', ms = 5000) {
        const caixa = $('aviso');
        caixa.className = tipo;
        caixa.textContent = texto;
        caixa.hidden = false;
        clearTimeout(temporizadorAviso);
        if (ms)
          temporizadorAviso = setTimeout(() => {
            caixa.hidden = true;
          }, ms);
      }
      const mensagemErro = (d) => (d && (d.erro || d.motivo || d.mensagem)) || 'Algo deu errado. Tente de novo.';
      const hora = (n) => {
        const t = String(n).padStart(4, '0');
        return t.slice(0, -2) + ':' + t.slice(-2);
      };
      const horaParaNumero = (s) => {
        const [h, m] = s.split(':').map(Number);
        return h * 100 + m;
      };
      // Os horários das caronas são os do fuso do consórcio (Brasília, UTC-3), qualquer que seja o fuso do navegador
      const dia = (ts) => {
        if (!ts) return '';
        const d = new Date((ts - 3 * 3600) * 1000).toISOString();
        return `${d.slice(8, 10)}/${d.slice(5, 7)}`;
      };
      const hojeNoConsorcio = () => new Date(Date.now() - 3 * 3600 * 1000).toISOString().slice(0, 10);
      const dataHora = (ts) => (ts ? new Date(ts * 1000).toLocaleString('pt-BR') : 'origem');

      // ---------- assinatura (Ed25519) ----------
      // Mesmo formato do servidor (assinatura.cpp): cada campo entra como "<bytes>:<texto>;"
      const bytesUtf8 = new TextEncoder();
      const paraHex = (u8) => Array.from(u8, (b) => b.toString(16).padStart(2, '0')).join('');
      const deHex = (s) => Uint8Array.from(s.match(/../g) || [], (h) => parseInt(h, 16));
      const campo = (v) => `${bytesUtf8.encode(String(v)).length}:${v};`;
      const mensagemDaTransacao = (t) =>
        'vaijunto-tx-v1;' + [t.tipo, t.origem, t.destino, t.valor, t.detalhe, t.nonce].map(campo).join('');
      const mensagemDaRequisicao = (metodo, alvo, ts, conta) =>
        'vaijunto-req-v1;' + [metodo, alvo, ts, conta].map(campo).join('');
      const assinarTexto = (privadaHex, texto) =>
        paraHex(nacl.sign.detached(bytesUtf8.encode(texto), deHex(privadaHex)));
      const chaveValida = (h) => /^[0-9a-fA-F]{128}$/.test(h);
      const chavePublicaDe = (h) => h.slice(64).toLowerCase();

      // O par de chaves sai da conta + senha. Não dá para usar crypto.subtle (PBKDF2): ele só existe em
      // HTTPS/localhost, e o painel é servido em http://IP:porta. Então o "alongamento" da senha é feito
      // repetindo o SHA-512 do próprio nacl.js, o que torna cada tentativa de adivinhar a senha mais cara.
      // A conta entra na mistura para que duas pessoas com a mesma senha não tenham a mesma chave.
      const ITERACOES_DA_SENHA = 30000;
      function parDeChavesDaSenha(conta, senha) {
        let h = nacl.hash(bytesUtf8.encode('vaijunto-v1:' + conta + ':' + senha));
        for (let i = 0; i < ITERACOES_DA_SENHA; i++) h = nacl.hash(h);
        return nacl.sign.keyPair.fromSeed(h.slice(0, 32));
      }

      function nonceNovo() {
        // inteiro aleatório < 2^52 (cabe em número do JavaScript e em long long)
        const a = new Uint32Array(2);
        crypto.getRandomValues(a);
        return (a[0] & 0xfffff) * 4294967296 + a[1] + 1;
      }

      // Monta e assina uma transação em nome da conta logada
      function assinarTransacao(tx, privada = sessao.privada, origem = sessao.conta) {
        const t = {
          tipo: tx.tipo,
          origem,
          destino: tx.destino ?? '',
          valor: tx.valor ?? 0,
          detalhe: tx.detalhe ?? '',
          nonce: nonceNovo(),
        };
        t.assinatura = assinarTexto(privada, mensagemDaTransacao(t));
        return t;
      }

      // Em corpo/tx: 'tx' descreve a TRANSAÇÃO que o servidor vai montar a partir da requisição
      // ({tipo, destino, valor, detalhe}); ela é assinada aqui e a assinatura segue nos cabeçalhos.
      async function api(metodo, caminho, corpo, tx) {
        const opcoes = { method: metodo, headers: {}, cache: 'no-store' };
        if (sessao && caminho.startsWith('/api/cliente/')) {
          opcoes.headers['X-Conta'] = sessao.conta;
          if (metodo === 'GET') {
            const ts = Math.floor(Date.now() / 1000);
            opcoes.headers['X-Timestamp'] = String(ts);
            opcoes.headers['X-Assinatura'] = assinarTexto(
              sessao.privada,
              mensagemDaRequisicao('GET', caminho, ts, sessao.conta),
            );
          } else if (tx) {
            const assinada = assinarTransacao(tx);
            opcoes.headers['X-Nonce'] = String(assinada.nonce);
            opcoes.headers['X-Assinatura'] = assinada.assinatura;
          }
        }
        if (corpo !== undefined) {
          opcoes.headers['Content-Type'] = 'application/json';
          opcoes.body = JSON.stringify(corpo);
        }
        try {
          const r = await fetch(caminho, opcoes);
          let dados = null;
          try {
            dados = await r.json();
          } catch {}
          return { ok: r.ok, status: r.status, dados };
        } catch {
          return { ok: false, status: 0, dados: { erro: 'Não consegui falar com este servidor.' } };
        }
      }

      // Roda uma ação demorada (o servidor espera o consenso) travando o botão enquanto isso
      async function comEspera(botao, texto, tarefa) {
        const original = botao.textContent;
        botao.disabled = true;
        botao.textContent = 'Aguarde…';
        aviso(texto, 'espera', 0);
        try {
          return await tarefa();
        } finally {
          botao.disabled = false;
          botao.textContent = original;
        }
      }

      // Cada carona nasce de uma transação no ledger: id = C<bloco>-<posição>
      async function lerCaronasDoLedger() {
        const mapa = {};
        try {
          const blocos = await (await fetch('/api/consorcio/chain', { cache: 'no-store' })).json();
          for (const bloco of blocos) {
            bloco.txs.forEach((tx, i) => {
              if (tx.tipo !== 'CARONA') return;
              const [de, para, vagas, preco, partida, chegada, saida] = tx.detalhe.split('|');
              const id = `C${bloco.indice}-${i}`;
              mapa[id] = {
                id,
                motorista: tx.origem,
                de,
                para,
                vagas: +vagas,
                preco: +preco,
                partida: +partida,
                chegada: +chegada,
                saida: +saida,
              };
            });
          }
        } catch {}
        return mapa;
      }

      // ---------- entrada ----------
      // Calcular a chave leva um instante (centenas de ms, mais em celular): deixa o aviso aparecer antes.
      async function chaveDaConta(conta, senha) {
        aviso('Conferindo a senha…', 'espera', 0);
        await new Promise((resolver) => setTimeout(resolver, 30));
        return paraHex(parDeChavesDaSenha(conta, senha).secretKey);
      }

      async function entrar() {
        const conta = $('login-conta').value.trim();
        const senha = $('login-senha').value;
        if (!NOME_VALIDO.test(conta)) return aviso('Use só letras, números, _ e - no nome da conta (até 32).', 'erro');
        if (!senha) return aviso('Digite a senha.', 'erro');

        const botao = $('btn-entrar');
        botao.disabled = true;
        try {
          const privada = await chaveDaConta(conta, senha);
          sessao = { conta, privada };
          const r = await api('GET', '/api/cliente/eu');

          // Conta inexistente, chave que não bate e senha errada dão a mesma resposta (não revela quais contas existem)
          const falhouLogin = !r.ok && (r.status === 401 || r.status === 404);
          if (falhouLogin || (r.ok && r.dados.chavePublica && r.dados.chavePublica !== chavePublicaDe(privada))) {
            sessao = null;
            return aviso('Conta ou senha incorretos.', 'erro', 7000);
          }
          if (!r.ok) {
            sessao = null;
            return aviso(mensagemErro(r.dados), 'erro', 8000);
          }

          sessionStorage.setItem('vaijunto', JSON.stringify({ conta, privada }));
          $('login-senha').value = '';
          $('login-confirmar').value = '';
          $('rotulo-confirmar').hidden = true;
          $('aviso').hidden = true;
          mostrarApp(r.dados);
        } finally {
          botao.disabled = false;
        }
      }

      // Deriva o par de chaves da senha e registra a chave PÚBLICA no ledger (transação CADASTRO).
      // No primeiro clique só aparece o campo de confirmação; o segundo cria a conta.
      async function criarConta() {
        const conta = $('login-conta').value.trim();
        const senha = $('login-senha').value;
        if (!NOME_VALIDO.test(conta)) return aviso('Use só letras, números, _ e - no nome da conta (até 32).', 'erro');

        if (senha.length < TAMANHO_MINIMO_SENHA)
          return aviso('A senha precisa ter pelo menos ' + TAMANHO_MINIMO_SENHA + ' caracteres.', 'erro');

        if ($('rotulo-confirmar').hidden) {
          $('rotulo-confirmar').hidden = false;
          $('login-confirmar').focus();
          return aviso(
            'Repita a senha e clique em "Criar conta nova" de novo. Lembre: ela não pode ser recuperada.',
            '',
            8000,
          );
        }
        if ($('login-confirmar').value !== senha) return aviso('As duas senhas são diferentes.', 'erro');

        const existente = await api('GET', '/api/cliente/usuarios/' + conta);
        if (existente.status === 200) return aviso('O nome "' + conta + '" já está em uso. Escolha outro.', 'erro');

        aviso('Preparando a sua conta…', 'espera', 0);
        await new Promise((resolver) => setTimeout(resolver, 30));
        const par = parDeChavesDaSenha(conta, senha);
        const privada = paraHex(par.secretKey);
        const publica = paraHex(par.publicKey);
        const cadastro = assinarTransacao({ tipo: 'CADASTRO', detalhe: publica }, privada, conta); // assinada com a chave nova

        await comEspera($('btn-criar'), 'Criando a sua conta…', async () => {
          const r = await api('POST', '/api/cliente/usuarios', {
            conta,
            chavePublica: publica,
            nonce: cadastro.nonce,
            assinatura: cadastro.assinatura,
          });
          if (!r.ok) return aviso(mensagemErro(r.dados), 'erro', 9000);
          await entrar();
          aviso('Conta criada! Você recebeu 200 tokens de bônus. Guarde a senha: ela não pode ser recuperada.', 'ok', 10000);
        });
      }

      function mostrarApp(eu) {
        $('tela-login').hidden = true;
        $('tela-app').hidden = false;
        $('side').appendChild($('aviso')); // mensagens passam para o rodapé do painel
        $('mapa').appendChild($('atalhos')); // atalhos do servidor ficam sobre o mapa
        $('app-conta').textContent = eu.nome;
        $('app-saldo').textContent = eu.saldo;
        const k = REINOS.findIndex((r) => r.nome === eu.servidor);
        desenharReino(k < 0 ? 0 : k).then(ajustar); // o app acabou de aparecer: reenquadra o mapa
        abrirAba('buscar');
        clearInterval(temporizadorSaldo);
        temporizadorSaldo = setInterval(atualizarSaldo, 5000);
      }

      function sair() {
        sessao = null;
        sessionStorage.removeItem('vaijunto');
        clearInterval(temporizadorSaldo);
        $('tela-app').hidden = true;
        $('tela-login').hidden = false;
        $('lbox').appendChild($('aviso'));
        $('tela-login').appendChild($('atalhos'));
        $('aviso').hidden = true;
        $('login-senha').value = '';
        $('login-confirmar').value = '';
        $('rotulo-confirmar').hidden = true;
      }

      async function atualizarSaldo() {
        if (!sessao) return;
        const r = await api('GET', '/api/cliente/eu');
        if (r.ok) $('app-saldo').textContent = r.dados.saldo;
      }

      // ---------- abas ----------
      function abrirAba(nome) {
        document.querySelectorAll('.aba').forEach((s) => {
          s.hidden = s.id !== 'aba-' + nome;
        });
        document
          .querySelectorAll('#abas button[data-aba]')
          .forEach((b) => b.classList.toggle('ativa', b.dataset.aba === nome));
        const carregar = {
          buscar: carregarAbertas,
          oferecer: iniciarFormulario,
          caronas: carregarMinhasCaronas,
          passagens: carregarPassagens,
          extrato: carregarExtrato,
          avaliacoes: carregarAvaliacoes,
        }[nome];
        if (carregar) carregar();
        pintarMapa();
      }

      // ---------- buscar viagem ----------
      function htmlTrecho(t) {
        return `<div class="trecho">
      <div class="rota">${esc(t.de)}<i>→</i>${esc(t.para)}</div>
      <div class="meta">${dia(t.saida)} ${hora(t.partida)} às ${hora(t.chegada)} · ${esc(t.motorista)} <span class="nota-inline" data-nota-motorista="${esc(t.motorista)}">· nota carregando…</span> · ${t.vagasLivres ?? t.vagas} vaga(s)</div>
      <div class="val">${t.preco} tokens</div>
    </div>`;
      }

      const cacheNotas = new Map();
      async function notaDaConta(conta) {
        if (!cacheNotas.has(conta)) {
          cacheNotas.set(conta, api('GET', '/api/cliente/usuarios/' + encodeURIComponent(conta) + '/avaliacoes')
            .then((r) => r.ok ? r.dados : null).catch(() => null));
        }
        return cacheNotas.get(conta);
      }
      async function preencherNotasMotoristas(raiz) {
        await Promise.all([...raiz.querySelectorAll('[data-nota-motorista]')].map(async (el) => {
          const d = await notaDaConta(el.dataset.notaMotorista);
          el.textContent = d && d.total ? '· ★ ' + Number(d.media).toFixed(1) + ' (' + d.total + ')' : '· sem avaliações';
        }));
      }

      function htmlItinerario(it, i) {
        const trechos = it.trechos
          .map((t, k) => {
            const espera =
              k > 0
                ? `<div class="conexao">Conexão em ${esc(t.de)}: espera de ${esperaEntreTrechos(it.trechos[k - 1], t)}</div>`
                : '';
            return espera + htmlTrecho(t);
          })
          .join('');
        const rotulo = it.trechos.length === 1 ? 'Direto' : `${it.trechos.length} trechos`;
        return `<div class="cartao">
      <div class="cab"><h3>${rotulo} · chega às ${hora(it.chegada)}</h3>
        <div class="preco">${it.precoTotal} <small>tokens</small></div></div>
      ${trechos}
      <div class="acoes"><button class="btn forte" data-reservar="${i}">Reservar</button></div>
    </div>`;
      }

      // Espera entre a chegada de um trecho e a saída do próximo (usa os instantes absolutos: vale também se forem em dias diferentes)
      function esperaEntreTrechos(anterior, proximo) {
        const minutos = (n) => Math.floor(n / 100) * 60 + (n % 100);
        const dif = Math.round(
          (proximo.saida - (anterior.saida + (minutos(anterior.chegada) - minutos(anterior.partida)) * 60)) / 60,
        );
        return dif >= 60
          ? `${Math.floor(dif / 60)}h${dif % 60 ? String(dif % 60).padStart(2, '0') : ''}`
          : `${dif} min`;
      }

      function esperaEntre(chegada, partida) {
        const minutos = (n) => Math.floor(n / 100) * 60 + (n % 100);
        const dif = minutos(partida) - minutos(chegada);
        return dif >= 60
          ? `${Math.floor(dif / 60)}h${dif % 60 ? String(dif % 60).padStart(2, '0') : ''}`
          : `${dif} min`;
      }

      let itinerariosAtuais = [];

      async function buscar() {
        const origem = $('busca-origem').value.trim();
        const destino = $('busca-destino').value.trim();
        if (!NOME_VALIDO.test(origem) || !NOME_VALIDO.test(destino) || origem === destino) {
          return aviso('Informe duas cidades diferentes, sem espaços nem acentos.', 'erro');
        }
        const r = await api(
          'GET',
          `/api/cliente/itinerarios?origem=${encodeURIComponent(origem)}&destino=${encodeURIComponent(destino)}`,
        );
        const caixa = $('resultado-busca');
        if (!r.ok) {
          caixa.innerHTML = '';
          return aviso(mensagemErro(r.dados), 'erro');
        }

        itinerariosAtuais = r.dados;
        caixa.innerHTML = r.dados.length
          ? `<h2>${r.dados.length} opção(ões) de ${esc(origem)} para ${esc(destino)}</h2>` +
            r.dados.map(htmlItinerario).join('')
          : `<p class="vazio">Nenhuma carona com vaga liga ${esc(origem)} a ${esc(destino)} agora. Veja as abertas abaixo ou ofereça uma.</p>`;
        preencherNotasMotoristas(caixa);
      }

      async function reservar(indice, botao) {
        const it = itinerariosAtuais[indice];
        if (!it) return;
        if (!confirm(`Reservar ${it.trechos.length} trecho(s) por ${it.precoTotal} tokens?`)) return;

        await comEspera(botao, 'Reservando…', async () => {
          // Uma única transação para o itinerário todo: o ledger reserva todos os trechos ou nenhum
          const ids = it.trechos.map((t) => t.id);
          const r = await api(
            'POST',
            '/api/cliente/itinerarios',
            { caronas: ids },
            { tipo: 'RESERVA_ITINERARIO', detalhe: ids.join(',') },
          );
          if (r.ok) {
            aviso('Reserva confirmada!', 'ok');
            $('resultado-busca').innerHTML = '';
          } else {
            aviso(`Nenhum trecho foi reservado: ${mensagemErro(r.dados)}`, 'erro', 9000);
          }
          atualizarSaldo();
          carregarAbertas();
        });
      }

      async function carregarAbertas() {
        const r = await api('GET', '/api/consorcio/trechos');
        const lista = Array.isArray(r.dados) ? r.dados : [];
        $('lista-cidades').innerHTML = [...new Set(lista.flatMap((t) => [t.de, t.para]))]
          .map((c) => `<option value="${esc(c)}">`)
          .join('');
        cidadesAbertas = new Set(lista.flatMap((t) => [t.de, t.para]));
        pintarMapa();
        $('abertas').innerHTML = lista.length
          ? lista.map((t) => `<div class="cartao">${htmlTrecho(t)}</div>`).join('')
          : '<p class="vazio">Nenhuma carona aberta no momento.</p>';
      }

      // ---------- oferecer carona ----------
      let contadorTrechos = 0;

      function iniciarFormulario() {
        if (!$('data-viagem').value) $('data-viagem').value = hojeNoConsorcio();
        if (!$('form-trechos').children.length) adicionarTrecho();
      }

      function adicionarTrecho() {
        const existentes = document.querySelectorAll('#form-trechos .trechoForm');
        const anterior = existentes[existentes.length - 1];
        const id = ++contadorTrechos;
        const deInicial = anterior ? anterior.querySelector('[name=para]').value : '';
        const partidaInicial = anterior ? anterior.querySelector('[name=chegada]').value : '08:00';

        const bloco = document.createElement('div');
        bloco.className = 'trechoForm';
        bloco.innerHTML = `
      <div class="topoForm"><span>Trecho</span>${existentes.length ? '<button class="btn leve" data-remover>Remover</button>' : ''}</div>
      <div class="linha">
        <label class="fld"><span>De</span><input name="de" value="${esc(deInicial)}" maxlength="32" list="lista-cidades"></label>
        <label class="fld"><span>Para</span><input name="para" maxlength="32" list="lista-cidades"></label>
        <label class="fld"><span>Saída</span><input name="partida" type="time" value="${esc(partidaInicial)}"></label>
        <label class="fld"><span>Chegada</span><input name="chegada" type="time"></label>
        <label class="fld"><span>Vagas</span><input name="vagas" type="number" min="1" max="100" value="3"></label>
        <label class="fld"><span>Preço (tokens)</span><input name="preco" type="number" min="0" value="20"></label>
      </div>`;
        $('form-trechos').appendChild(bloco);
        carregarAbertas();
      }

      function lerTrechosDoFormulario() {
        const trechos = [];
        const data = $('data-viagem').value;
        if (!data) throw 'Escolha a data da viagem.';
        for (const bloco of document.querySelectorAll('#form-trechos .trechoForm')) {
          const v = (nome) => bloco.querySelector(`[name=${nome}]`).value.trim();
          const trecho = {
            de: v('de'),
            para: v('para'),
            vagas: parseInt(v('vagas'), 10),
            preco: parseInt(v('preco'), 10),
            partida: v('partida') ? horaParaNumero(v('partida')) : NaN,
            chegada: v('chegada') ? horaParaNumero(v('chegada')) : NaN,
          };
          if (!NOME_VALIDO.test(trecho.de) || !NOME_VALIDO.test(trecho.para))
            throw 'Cidades: use só letras, números, _ e -, sem espaços nem acentos.';
          if (trecho.de === trecho.para) throw 'Origem e destino do trecho são iguais.';
          // Instante da saída em segundos Unix, com o fuso do consórcio escrito no texto (não depende do fuso do navegador)
          trecho.saida = v('partida') ? Math.floor(new Date(`${data}T${v('partida')}:00-03:00`).getTime() / 1000) : NaN;
          if ([trecho.vagas, trecho.preco, trecho.partida, trecho.chegada, trecho.saida].some(Number.isNaN))
            throw 'Preencha data, vagas, preço e horários.';
          if (trecho.saida <= Date.now() / 1000)
            throw `A saída de ${trecho.de} → ${trecho.para} precisa ser no futuro.`;
          if (trecho.chegada <= trecho.partida) throw `A chegada em ${trecho.para} precisa ser depois da saída.`;
          trechos.push(trecho);
        }
        return trechos;
      }

      async function publicar() {
        let trechos;
        try {
          trechos = lerTrechosDoFormulario();
        } catch (m) {
          return aviso(m, 'erro');
        }

        await comEspera($('btn-publicar'), 'Publicando…', async () => {
          // O detalhe da transação CARONA tem de sair idêntico ao que o servidor monta (ver detalheDoTrecho em protocoloCliente.cpp)
          const detalheDoTrecho = (t) => `${t.de}|${t.para}|${t.vagas}|${t.preco}|${t.partida}|${t.chegada}|${t.saida}`;
          const txDoTrecho = (t) => ({ tipo: 'CARONA', destino: '', valor: 0, detalhe: detalheDoTrecho(t) });
          // Na rota, cada trecho é uma transação e leva o seu nonce e a sua assinatura dentro do JSON
          const r =
            trechos.length === 1
              ? await api('POST', '/api/cliente/caronas', trechos[0], txDoTrecho(trechos[0]))
              : await api('POST', '/api/cliente/rotas', {
                  trechos: trechos.map((t) => {
                    const a = assinarTransacao(txDoTrecho(t));
                    return { ...t, nonce: a.nonce, assinatura: a.assinatura };
                  }),
                });
          if (r.ok) {
            aviso(trechos.length === 1 ? 'Carona publicada!' : 'Rota publicada!', 'ok');
            $('form-trechos').innerHTML = '';
            abrirAba('caronas');
          } else {
            aviso(mensagemErro(r.dados), 'erro', 9000);
          }
        });
      }

      // ---------- minhas caronas (motorista) ----------
      async function carregarMinhasCaronas() {
        const r = await api('GET', '/api/cliente/caronas');
        const caixa = $('minhas-caronas');
        if (!r.ok) return (caixa.innerHTML = `<p class="vazio">${esc(mensagemErro(r.dados))}</p>`);
        if (!r.dados.length) return (caixa.innerHTML = '<p class="vazio">Você ainda não ofereceu nenhuma carona.</p>');

        caixa.innerHTML = r.dados
          .slice()
          .reverse()
          .map((c) => {
            const aberta = c.estado === 'ABERTA';
            const ganho = c.passageiros.length * c.preco;
            return `<div class="cartao">
        <div class="cab"><h3>${esc(c.de)} → ${esc(c.para)} <span class="selo ${esc(c.estado)}">${esc(c.estado)}</span></h3>
          <div class="preco">${c.preco} <small>tokens por vaga</small></div></div>
        <div class="meta dica">${dia(c.saida)} ${hora(c.partida)} às ${hora(c.chegada)} · ${c.vagasLivres} de ${c.vagas} vagas livres</div>
        <div>${c.passageiros.length ? 'Passageiros: ' + c.passageiros.map(esc).join(', ') : 'Sem passageiros por enquanto.'}</div>
        <div class="acoes"><button class="btn leve" data-detalhes-carona="${esc(c.id)}">Detalhes do trecho</button></div>
        ${
          aberta
            ? `<div class="acoes">
          <button class="btn forte" data-concluir="${esc(c.id)}">Solicitar conclusão</button>
          <button class="btn perigo" data-cancelar-carona="${esc(c.id)}">Cancelar carona</button></div>`
            : c.estado === 'AGUARDANDO_CONFIRMACOES'
              ? '<p class="dica">Aguardando confirmação individual dos passageiros. Os pagamentos permanecem bloqueados.</p>'
              : ''
        }
      </div>`;
          })
          .join('');
      }

      async function abrirDetalhesTrecho(id) {
        const r = await api('GET', '/api/cliente/caronas');
        if (!r.ok) return aviso(mensagemErro(r.dados), 'erro');
        const c = r.dados.find((x) => x.id === id);
        if (!c) return aviso('Não foi possível localizar esse trecho.', 'erro');
        const ps = c.passageirosDetalhes || [];
        const [notas, pendentes] = await Promise.all([
          Promise.all(ps.map((x) => notaDaConta(x.passageiro))),
          api('GET', '/api/cliente/avaliacoes/pendentes'),
        ]);
        const disponiveis = new Map((pendentes.ok ? pendentes.dados : []).filter((x) => x.carona === id).map((x) => [x.reserva, x]));
        $('modal-detalhes').innerHTML =
          '<p class="dica">' + esc(c.de) + ' → ' + esc(c.para) + '</p>' +
          '<p class="dica">' + dia(c.saida) + ' · ' + hora(c.partida) + ' às ' + hora(c.chegada) + ' · ' + c.preco + ' tokens por vaga</p>' +
          '<h2>Passageiros neste trecho</h2>' +
          (ps.length ? ps.map((x, i) => {
            const n = notas[i];
            const media = n && n.total ? '★ ' + Number(n.media).toFixed(1) + ' (' + n.total + ' avaliação(ões))' : 'Sem avaliações';
            const pode = disponiveis.has(x.reserva);
            return '<div class="modal-passageiro"><div><strong>' + esc(x.passageiro) + '</strong><div class="dica">' + media + '</div></div>' +
              (pode ? '<button class="btn forte" data-avaliar="' + esc(x.passageiro) + '" data-avaliar-reserva="' + esc(x.reserva) + '">Avaliar passageiro</button>' : '<span class="dica">Avaliação indisponível</span>') +
              '</div>';
          }).join('') : '<p class="vazio">Nenhum passageiro reservado neste trecho.</p>');
        $('modal-trecho').hidden = false;
        $('fechar-modal').focus();
      }
      function fecharModalTrecho() { $('modal-trecho').hidden = true; }

      async function encerrarCarona(id, concluir, botao) {
        const pergunta = concluir
          ? 'Solicitar a conclusão? Cada passageiro precisará confirmar antes que sua parte seja liberada.'
          : 'Cancelar a carona? Os passageiros recebem os tokens de volta.';
        if (!confirm(pergunta)) return;
        await comEspera(botao, 'Processando…', async () => {
          const r = concluir
            ? await api('POST', `/api/cliente/caronas/${id}/concluir`, undefined, {
                tipo: 'CONCLUIR_CARONA',
                destino: id,
              })
            : await api('DELETE', `/api/cliente/caronas/${id}`, undefined, { tipo: 'CANCELAR_CARONA', destino: id });
          aviso(
            r.ok ? (concluir ? 'Solicitação registrada. Os passageiros precisam confirmar.' : 'Carona cancelada.') : mensagemErro(r.dados),
            r.ok ? 'ok' : 'erro',
          );
          atualizarSaldo();
          carregarMinhasCaronas();
        });
      }

      async function confirmarViagem(id, botao) {
        if (!confirm('Confirmar que você realizou esta viagem?')) return;
        await comEspera(botao, 'Registrando confirmação…', async () => {
          const dados = { tipo: 'CONFIRMAR_VIAGEM', destino: id };
          const r = await api('POST', '/api/cliente/passagens/' + id + '/confirmar', undefined, dados);
          aviso(r.ok ? 'Viagem confirmada. Pagamento liberado ao motorista.' : mensagemErro(r.dados), r.ok ? 'ok' : 'erro');
          atualizarSaldo();
          carregarPassagens();
        });
      }

      // ---------- minhas passagens (passageiro) ----------
      async function carregarPassagens() {
        const [r, caronas] = await Promise.all([api('GET', '/api/cliente/passagens'), lerCaronasDoLedger()]);
        const caixa = $('minhas-passagens');
        if (!r.ok) return (caixa.innerHTML = `<p class="vazio">${esc(mensagemErro(r.dados))}</p>`);
        if (!r.dados.length) return (caixa.innerHTML = '<p class="vazio">Você ainda não reservou nenhuma vaga.</p>');

        passagensAtuais = r.dados.map((p) => ({ ...p, saida: (caronas[p.carona] || {}).saida || 0 }));
        caixa.innerHTML = r.dados
          .slice()
          .reverse()
          .map((p) => {
            const c = caronas[p.carona];
            const rota = c ? `${esc(c.de)} → ${esc(c.para)}` : `Carona ${esc(p.carona)}`;
            const detalhe = c
              ? `${dia(c.saida)} ${hora(c.partida)} às ${hora(c.chegada)} · motorista ${esc(c.motorista)}`
              : '';
            const retido = p.retido ? `${p.retido} tokens retidos (cancelamento perto da saída)` : '';
            return `<div class="cartao">
        <div class="cab"><h3>${rota} <span class="selo ${esc(p.estado)}">${esc(p.estado)}</span></h3>
          <div class="preco">${p.valor} <small>tokens</small></div></div>
        <div class="dica">${[detalhe, retido].filter(Boolean).join(' · ')}</div>
        ${
          p.estado === 'AGUARDANDO_CONFIRMACAO'
            ? `<div class="acoes"><button class="btn forte" data-confirmar-viagem="${esc(p.id)}">Confirmar que viajei</button></div><p class="dica">O pagamento ao motorista só será liberado após sua confirmação.</p>`
            : p.estado === 'ATIVA'
              ? `<div class="acoes">${
                  p.itinerario
                    ? `<button class="btn perigo" data-cancelar-itinerario="${esc(p.itinerario)}">Cancelar itinerário inteiro</button>`
                    : `<button class="btn perigo" data-cancelar-reserva="${esc(p.id)}">Cancelar reserva</button>`
                }</div>`
              : ''
        }
        ${p.estado === 'CONCLUIDA' && c ? `<div class="acoes"><button class="btn leve" data-avaliar="${esc(c.motorista)}" data-avaliar-reserva="${esc(p.id)}">Avaliar Motorista</button></div>` : ''}
      </div>`;
          })
          .join('');
      }

      // Regras de cancelamento acordadas pelo consórcio (GET /api/consorcio/regras). Aqui só servem para AVISAR o
      // passageiro antes de cancelar: quem decide e aplica a retenção é a rede, pelo ledger.
      let regras = null;
      let passagensAtuais = []; // últimas passagens carregadas, com a saída de cada carona

      async function carregarRegras() {
        if (regras) return;
        try {
          regras = await (await fetch('/api/consorcio/regras', { cache: 'no-store' })).json();
        } catch {}
      }

      function textoDeRetencao(passagens) {
        if (!regras) return 'Se faltar pouco para a saída, uma parte dos tokens fica retida.';
        const agora = Math.floor(Date.now() / 1000);
        let retido = 0,
          total = 0,
          jaSairam = 0;
        for (const p of passagens) {
          if (!p.saida) continue;
          const antecedencia = p.saida - agora;
          if (antecedencia <= 0) {
            jaSairam++;
            continue;
          }
          const pct =
            antecedencia < regras.antecedenciaTardiaSegundos
              ? regras.percentualRetidoTardio
              : antecedencia < regras.antecedenciaSemRetencaoSegundos
                ? regras.percentualRetidoProximo
                : 0;
          retido += Math.floor((p.valor * pct) / 100);
          total += p.valor;
        }
        if (!total && jaSairam) return 'Atenção: a carona já saiu e não pode mais ser cancelada.';
        return retido > 0
          ? `Atenção: faltando pouco para a saída, ${retido} de ${total} tokens ficam retidos (vão para o motorista) e o resto volta para você.`
          : 'Faltam mais de 24h: todos os tokens voltam para você.';
      }

      async function cancelarItinerario(id, botao) {
        await carregarRegras();
        const trechos = passagensAtuais.filter((p) => p.itinerario === id && p.estado === 'ATIVA');
        if (!confirm(`Cancelar o itinerário inteiro? ${textoDeRetencao(trechos)}`)) return;
        await comEspera(botao, 'Processando…', async () => {
          const r = await api('DELETE', `/api/cliente/itinerarios/${id}`, undefined, {
            tipo: 'CANCELAR_ITINERARIO',
            destino: id,
          });
          aviso(r.ok ? 'Itinerário cancelado.' : mensagemErro(r.dados), r.ok ? 'ok' : 'erro');
          atualizarSaldo();
          carregarPassagens();
        });
      }

      async function cancelarReserva(id, botao) {
        await carregarRegras();
        if (!confirm(`Cancelar esta reserva? ${textoDeRetencao(passagensAtuais.filter((p) => p.id === id))}`)) return;
        await comEspera(botao, 'Processando…', async () => {
          const r = await api('DELETE', `/api/cliente/reservas/${id}`, undefined, {
            tipo: 'CANCELAR_RESERVA',
            destino: id,
          });
          aviso(r.ok ? 'Reserva cancelada.' : mensagemErro(r.dados), r.ok ? 'ok' : 'erro');
          atualizarSaldo();
          carregarPassagens();
        });
      }

      // ---------- extrato ----------
      const NOMES_DE_TIPO = {
        TRANSFERENCIA: 'Transferência',
        CARONA: 'Carona publicada',
        RESERVA: 'Reserva',
        RESERVA_ITINERARIO: 'Reserva de viagem',
        CANCELAR_RESERVA: 'Reserva cancelada',
        CANCELAR_ITINERARIO: 'Viagem cancelada',
        CANCELAR_CARONA: 'Carona cancelada',
        CONCLUIR_CARONA: 'Carona concluída',
        AVALIACAO: 'Avaliação',
        CADASTRO: 'Conta criada',
      };
      async function carregarExtrato() {
        const r = await api('GET', '/api/cliente/reservas');
        const caixa = $('extrato');
        if (!r.ok) return (caixa.innerHTML = `<p class="vazio">${esc(mensagemErro(r.dados))}</p>`);
        if (!r.dados.length) return (caixa.innerHTML = '<p class="vazio">Nenhuma movimentação ainda.</p>');

        caixa.innerHTML = r.dados
          .slice()
          .reverse()
          .map((m) => {
            const sinal = m.valor > 0 ? (m.destino === sessao.conta ? 'mais' : 'menos') : '';
            const valor = m.valor > 0 ? (sinal === 'mais' ? '+' : '−') + m.valor : '';
            const alvo = m.destino ? ` → ${esc(m.destino)}` : '';
            const nota = m.detalhe ? ` · ${esc(m.detalhe)}` : '';
            return `<div class="mov"><div class="t">${esc(NOMES_DE_TIPO[m.tipo] || m.tipo)}</div><div class="v ${sinal}">${valor}</div>
        <div class="d">${esc(m.origem)}${alvo}${nota} · ${dataHora(m.timestamp)}</div></div>`;
          })
          .join('');
      }

      async function enviarTokens() {
        const destino = $('env-destino').value.trim();
        const valor = parseInt($('env-valor').value, 10);
        if (!NOME_VALIDO.test(destino) || destino === sessao.conta)
          return aviso('Informe outra conta como destino.', 'erro');
        if (!(valor > 0)) return aviso('A quantidade precisa ser maior que zero.', 'erro');

        await comEspera($('btn-enviar'), 'Enviando…', async () => {
          const dados = { tipo: 'TRANSFERENCIA', destino, valor, detalhe: $('env-detalhe').value.trim() };
          const r = await api('POST', '/api/cliente/reservas', dados, dados);
          aviso(r.ok ? `${valor} tokens enviados para ${destino}.` : mensagemErro(r.dados), r.ok ? 'ok' : 'erro');
          if (r.ok) {
            $('env-valor').value = '';
            $('env-detalhe').value = '';
          }
          atualizarSaldo();
          carregarExtrato();
        });
      }

      // ---------- avaliações ----------
      // Uma avaliação é uma transação AVALIACAO sem tokens (valor 0): destino = conta avaliada e
      // detalhe = "<nota de 1 a 5>|<comentário>". GET /api/cliente/reservas já devolve as transações em que
      // a conta é origem ou destino, então as feitas e as recebidas saem da mesma chamada.
      const estrelas = (n) => '★'.repeat(n) + '☆'.repeat(5 - n);

      function lerAvaliacao(m) {
        const partes = String(m.detalhe || '').split('|');
        const reserva = partes.shift();
        const nota = parseInt(partes.shift(), 10);
        if (!reserva || !(nota >= 1 && nota <= 5)) return null;
        return { ...m, reserva, nota, comentario: partes.join('|') };
      }

      function htmlAvaliacao(a, quem) {
        return `<div class="cartao">
      <div class="cab"><h3>${esc(quem)}</h3><div class="nota">${estrelas(a.nota)}</div></div>
      ${a.comentario ? `<div>${esc(a.comentario)}</div>` : ''}
      <div class="dica">${dataHora(a.timestamp)}</div>
    </div>`;
      }

      async function carregarAvaliacoes() {
        const [r, pendentes] = await Promise.all([
          api('GET', '/api/cliente/reservas'),
          api('GET', '/api/cliente/avaliacoes/pendentes'),
        ]);
        const opcoes = pendentes.ok ? pendentes.dados : [];
        $('av-reserva').innerHTML = '<option value="">Selecione uma viagem concluída…</option>' +
          opcoes.map((p) => `<option value="${esc(p.reserva)}" data-avaliado="${esc(p.avaliado)}">${esc(p.de)} → ${esc(p.para)} · ${esc(p.avaliado)} · ${esc(p.reserva)}</option>`).join('');
        if (reservaPendenteParaSelecionar) {
          $('av-reserva').value = reservaPendenteParaSelecionar;
          reservaPendenteParaSelecionar = '';
        }
        $('av-reserva').onchange = () => {
          const opcao = $('av-reserva').selectedOptions[0];
          $('av-conta').value = opcao ? opcao.dataset.avaliado || '' : '';
        };
        $('av-reserva').dispatchEvent(new Event('change'));
        if (!r.ok) {
          $('avaliacoes-recebidas').innerHTML = `<p class="vazio">${esc(mensagemErro(r.dados))}</p>`;
          return;
        }
        const todas = r.dados
          .filter((m) => m.tipo === 'AVALIACAO')
          .map(lerAvaliacao)
          .filter(Boolean)
          .reverse();
        const recebidas = todas.filter((a) => a.destino === sessao.conta && a.origem !== sessao.conta);
        const feitas = todas.filter((a) => a.origem === sessao.conta);

        $('resumo-avaliacoes').innerHTML = recebidas.length
          ? `<div class="resumoNota"><span class="num">${(recebidas.reduce((s, a) => s + a.nota, 0) / recebidas.length).toFixed(1)}</span>
           <span class="nota">${estrelas(Math.round(recebidas.reduce((s, a) => s + a.nota, 0) / recebidas.length))}</span>
           <span class="dica">${recebidas.length} avaliação(ões)</span></div>`
          : '<p class="vazio">Você ainda não foi avaliado.</p>';
        $('avaliacoes-recebidas').innerHTML = recebidas.length
          ? recebidas.map((a) => htmlAvaliacao(a, 'de ' + a.origem)).join('')
          : '<p class="vazio">Nenhuma avaliação recebida.</p>';
        $('avaliacoes-feitas').innerHTML = feitas.length
          ? feitas.map((a) => htmlAvaliacao(a, 'para ' + a.destino)).join('')
          : '<p class="vazio">Você ainda não avaliou ninguém.</p>';
      }

      async function enviarAvaliacao() {
        const reserva = $('av-reserva').value;
        const destino = $('av-conta').value.trim();
        const nota = parseInt($('av-nota').value, 10);
        const comentario = $('av-comentario').value.trim();
        if (!reserva) return aviso('Selecione uma viagem concluída que ainda esteja disponível para avaliação.', 'erro');
        if (!NOME_VALIDO.test(destino) || destino === sessao.conta) return aviso('Conta avaliada inválida.', 'erro');
        if (!(nota >= 1 && nota <= 5)) return aviso('A nota precisa ser um número de 1 a 5.', 'erro');
        if (comentario.length > 80) return aviso('O comentário pode ter até 80 caracteres.', 'erro');

        await comEspera($('btn-avaliar'), 'Enviando a avaliação…', async () => {
          const tx = { tipo: 'AVALIACAO', destino, valor: 0, detalhe: `${reserva}|${nota}|${comentario}` };
          const corpo = { reserva, avaliado: destino, nota, comentario };
          const r = await api('POST', '/api/cliente/avaliacoes', corpo, tx);
          aviso(r.ok ? 'Avaliação enviada.' : mensagemErro(r.dados), r.ok ? 'ok' : 'erro');
          if (r.ok) {
            $('av-comentario').value = '';
            $('av-nota').value = '5';
            $('av-reserva').value = '';
            $('av-conta').value = '';
            carregarAvaliacoes();
          }
        });
      }

      // ---------- servidores ----------
      async function carregarServidores() {
        const r = await api('GET', '/api/consorcio/peers');
        if (!r.ok || !Array.isArray(r.dados)) return;
        const eu = r.dados.find((p) => p.eu);
        if (eu) $('no-nome').textContent = 'servidor ' + eu.nome;
        const seletor = $('trocar-no');
        seletor.innerHTML =
          '<option value="">Trocar de servidor…</option>' +
          r.dados
            .filter((p) => !p.eu)
            .map((p) => `<option value="${esc(p.url)}/cliente">${esc(p.nome)}</option>`)
            .join('');
        seletor.hidden = false;
        seletor.onchange = () => {
          if (seletor.value) location.href = seletor.value;
        };
      }

      // ---------- mapa da Terra-média (um só mapa, uma cor por servidor) ----------
      // Os 5 servidores dividem o MESMO mapa: cada um é uma região, com os seus locais em bolinhas da sua cor.
      // Os nomes dos locais são as "cidades" do ledger (sem espaços/acentos). Como o mapa é um só, dá para
      // clicar a origem em um servidor e o destino em outro, sem trocar de tela.
      // Posições em FRAÇÃO da imagem (x, y de 0 a 1), então valem para qualquer tamanho de imagem.
      // Para ajustar: Alt+clique no mapa mostra a fração do ponto clicado; copie para cá.
      const MAPA_IMG = 'terra-media'; // arquivo em imagens/ (a extensão é livre: jpg, png, webp)
      const REINOS = [
        {
          nome: 'Eriador',
          cor: '#8f9fb3',
          l: [
            ['Bree', 0.378, 0.289, 0],
            ['Fornost', 0.367, 0.209, 1],
            ['Rivendell', 0.447, 0.3, 1],
            ['Weathertop', 0.41, 0.265, 1],
            ['Grey_Havens', 0.263, 0.292, 1],
            ['Tharbad', 0.388, 0.458, 1],
            ['Moria', 0.471, 0.406, 1],
          ],
        },
        {
          nome: 'Rhovanion',
          cor: '#8fc3d6',
          l: [
            ['Erebor', 0.617, 0.182, 0],
            ['Iron_Hills', 0.725, 0.154, 1],
            ['Esgaroth', 0.608, 0.222, 1],
            ['Carrock', 0.564, 0.252, 1],
            ['Dol_Guldur', 0.596, 0.419, 1],
            ['Lorien', 0.517, 0.462, 1],
          ],
        },
        {
          nome: 'Rohan',
          cor: '#3f9a8a',
          l: [
            ['Edoras', 0.505, 0.64, 0],
            ['Isengard', 0.437, 0.517, 1],
            ['Fangorn', 0.482, 0.544, 1],
            ['Helms_Deep', 0.462, 0.612, 1],
            ['Dunland', 0.449, 0.474, 1],
          ],
        },
        {
          nome: 'Gondor',
          cor: '#a56ad6',
          l: [
            ['Minas_Tirith', 0.6, 0.705, 0],
            ['Osgiliath', 0.655, 0.736, 1],
            ['Pelargir', 0.63, 0.79, 1],
            ['Dol_Amroth', 0.5, 0.805, 1],
            ['Tolfalas', 0.52, 0.885, 1],
            ['Pinnath_Gelin', 0.41, 0.735, 1],
          ],
        },
        {
          nome: 'Mordor',
          cor: '#d0523a',
          l: [
            ['Barad_dur', 0.685, 0.68, 0],
            ['Morannon', 0.645, 0.616, 1],
            ['Udun', 0.628, 0.643, 1],
            ['Mount_Doom', 0.64, 0.695, 1],
            ['Gorgoroth', 0.672, 0.742, 1],
            ['Nurn', 0.712, 0.795, 1],
          ],
        },
      ];
      let dimensao = { w: 800, h: 560 };
      let tamanhoDoMapa = null;
      function carregarTamanhoDoMapa() {
        if (!tamanhoDoMapa) {
          tamanhoDoMapa = new Promise((ok) => {
            const im = new Image();
            im.onload = () => ok({ w: im.naturalWidth, h: im.naturalHeight });
            im.onerror = () => ok(null);
            im.src = '/imagens/' + MAPA_IMG;
          });
        }
        return tamanhoDoMapa;
      }
      let reinoAtual = 0; // servidor em destaque (mostra os nomes dos locais; todos os pontos continuam clicáveis)
      let mapaDesenhado = false;
      let cidadesAbertas = new Set();

      function pegarPar() {
        // campos de origem/destino da aba aberta
        const aba = (document.querySelector('#abas button.ativa') || {}).dataset?.aba;
        if (aba === 'buscar') return [$('busca-origem'), $('busca-destino')];
        if (aba === 'oferecer') {
          const f = [...document.querySelectorAll('#form-trechos .trechoForm')].pop();
          return f ? [f.querySelector('[name=de]'), f.querySelector('[name=para]')] : null;
        }
        return null;
      }

      function pintarMapa() {
        const par = pegarPar();
        const o = par ? par[0].value.trim() : '',
          d = par ? par[1].value.trim() : '';
        document.querySelectorAll('#mapa-svg g[data-c]').forEach((g) => {
          const n = g.dataset.c;
          const cor = n === o ? '#7be07b' : n === d ? '#ff7878' : cidadesAbertas.has(n) ? '#f2e46b' : 'transparent';
          g.querySelector('.anel').setAttribute('stroke', cor);
          g.querySelector('.anel').setAttribute(
            'stroke-width',
            ((n === o || n === d ? 4 : 2) * Math.max(dimensao.w, dimensao.h)) / 800,
          );
        });
      }

      function clicarCidade(n) {
        const par = pegarPar();
        if (!par) return aviso('Abra "Buscar viagem" ou "Oferecer carona" para escolher locais no mapa.', '');
        const [o, d] = par;
        if (!o.value.trim()) o.value = n;
        else if (!d.value.trim() && o.value.trim() !== n) d.value = n;
        else {
          o.value = n;
          d.value = '';
        }
        pintarMapa();
      }

      // Destaca um servidor: só liga os nomes da região, então o zoom e a posição do mapa não se perdem
      function focarReino() {
        document.querySelectorAll('#reinos button').forEach((b, k) => b.classList.toggle('on', k === reinoAtual));
        document.querySelectorAll('#mapa-svg g[data-c]').forEach((g) => {
          // todos os pontos aparecem; só a região em destaque mostra os nomes
          g.querySelector('.rot').style.display = +g.dataset.r === reinoAtual ? '' : 'none';
        });
      }

      async function desenharReino(i) {
        reinoAtual = i;
        focarReino();
        if (mapaDesenhado) return;
        mapaDesenhado = true; // o desenho acontece uma vez só

        const tam = await carregarTamanhoDoMapa();
        const W = tam ? tam.w : 800,
          H = tam ? tam.h : 560,
          e = Math.max(W, H) / 800; // e = escala dos marcadores
        dimensao = { w: W, h: H };
        ajustar();

        let h = '<rect x="-9000" y="-9000" width="20000" height="20000" fill="#0b1015"/>';
        if (tam) h += `<image href="/imagens/${MAPA_IMG}" x="0" y="0" width="${W}" height="${H}"/>`;
        REINOS.forEach((R, ri) =>
          R.l.forEach(([n, fx, fy, t]) => {
            const x = fx * W,
              y = fy * H,
              r = (t ? 8 : 6) * e;
            h +=
              `<g data-c="${n}" data-t="${t}" data-r="${ri}" style="cursor:pointer"><circle cx="${x}" cy="${y}" r="${18 * e}" fill="transparent"/>` +
              `<circle class="anel" cx="${x}" cy="${y}" r="${r * 1.8}" fill="none" stroke="transparent" stroke-width="${2 * e}"/>` +
              `<circle cx="${x}" cy="${y}" r="${r}" fill="${R.cor}" stroke="#000" stroke-width="${2 * e}"/>` +
              `<text class="rot" x="${x}" y="${y - r - 7 * e}" style="font-size:${13 * e}px;stroke-width:${3.5 * e}px">${n.replace(/_/g, ' ')}</text></g>`;
          }),
        );
        $('mapa-svg').innerHTML = h;
        focarReino();
        pintarMapa();
      }

      $('reinos').innerHTML = REINOS.map(
        (r, i) =>
          `<button class="btn" data-reino="${i}"><i class="pt" style="background:${r.cor}"></i>${r.nome}</button>`,
      ).join('');
      $('reinos').onclick = (e) => {
        const b = e.target.closest('button');
        if (b) desenharReino(+b.dataset.reino);
      };
      // Câmera do mapa: arrastar, zoom e tooltip funcionam alterando o viewBox
      const mapaSvg = $('mapa-svg');
      let vb = { x: 0, y: 0, w: 800, h: 560 }; // área visível atual
      let arrasto = null; // posição do ponteiro durante o arraste
      let moveu = false; // distingue "clique" de "arraste"

      function aplicarVB() {
        mapaSvg.setAttribute('viewBox', `${vb.x} ${vb.y} ${vb.w} ${vb.h}`);
      }

      // Encaixa a imagem do reino inteira na área disponível, centralizada
      function ajustar() {
        const r = $('mapa').getBoundingClientRect();
        if (!r.width || !r.height) return; // app ainda escondido
        const W = dimensao.w,
          H = dimensao.h,
          proporcao = r.width / r.height;
        vb.h = W / proporcao > H ? W / proporcao : H;
        vb.w = vb.h * proporcao;
        vb.x = (W - vb.w) / 2;
        vb.y = (H - vb.h) / 2;
        aplicarVB();
      }

      // Zoom em torno de um ponto da tela (cx, cy). fator < 1 aproxima.
      function zoom(fator, cx, cy) {
        const r = mapaSvg.getBoundingClientRect();
        if (!r.width) return;
        const mx = vb.x + ((cx - r.left) / r.width) * vb.w;
        const my = vb.y + ((cy - r.top) / r.height) * vb.h;
        const novaLargura = Math.min(dimensao.w * 1.6, Math.max(dimensao.w * 0.04, vb.w * fator));
        const k = novaLargura / vb.w;
        vb.x = mx - (mx - vb.x) * k;
        vb.y = my - (my - vb.y) * k;
        vb.w = novaLargura;
        vb.h *= k;
        aplicarVB();
      }
      const zoomCentro = (fator) => {
        const r = mapaSvg.getBoundingClientRect();
        zoom(fator, r.left + r.width / 2, r.top + r.height / 2);
      };

      mapaSvg.addEventListener('pointerdown', (e) => {
        arrasto = { x: e.clientX, y: e.clientY };
        moveu = false;
        mapaSvg.setPointerCapture(e.pointerId);
      });

      mapaSvg.addEventListener('pointermove', (e) => {
        // tooltip: nome · tipo · reino
        const g = e.target.closest && e.target.closest('g[data-c]');
        const tip = $('tip');
        if (g && !arrasto) {
          const r = $('mapa').getBoundingClientRect();
          tip.textContent =
            g.dataset.c.replace(/_/g, ' ') +
            ' · ' +
            (g.dataset.t === '0' ? 'Capital' : 'Local') +
            ' · ' +
            REINOS[+g.dataset.r].nome;
          tip.style.left = e.clientX - r.left + 'px';
          tip.style.top = e.clientY - r.top + 'px';
          tip.hidden = false;
        } else {
          tip.hidden = true;
        }

        // arrastar o mapa
        if (!arrasto) return;
        const r = mapaSvg.getBoundingClientRect();
        const dx = e.clientX - arrasto.x,
          dy = e.clientY - arrasto.y;
        if (Math.abs(dx) + Math.abs(dy) > 3) moveu = true;
        vb.x -= (dx * vb.w) / r.width;
        vb.y -= (dy * vb.h) / r.height;
        arrasto = { x: e.clientX, y: e.clientY };
        aplicarVB();
      });

      mapaSvg.addEventListener('pointerup', (e) => {
        arrasto = null;
        if (moveu) return; // foi arraste, não clique
        if (e.altKey) {
          // ajuda para posicionar os locais
          const p = mapaSvg.createSVGPoint();
          p.x = e.clientX;
          p.y = e.clientY;
          const q = p.matrixTransform(mapaSvg.getScreenCTM().inverse());
          return aviso(`x ${(q.x / dimensao.w).toFixed(2)}, y ${(q.y / dimensao.h).toFixed(2)}`, 'ok', 8000);
        }
        const alvo = document.elementFromPoint(e.clientX, e.clientY);
        const g = alvo && alvo.closest && alvo.closest('g[data-c]');
        if (g) clicarCidade(g.dataset.c);
      });
      mapaSvg.addEventListener('pointercancel', () => {
        arrasto = null;
      });

      mapaSvg.addEventListener(
        'wheel',
        (e) => {
          e.preventDefault();
          zoom(e.deltaY < 0 ? 0.85 : 1.18, e.clientX, e.clientY);
        },
        { passive: false },
      );

      $('zi').onclick = () => zoomCentro(0.7);
      $('zo').onclick = () => zoomCentro(1.4);

      // Botão ☰: esconde/mostra o painel mantendo o centro e a escala do mapa
      $('tg').onclick = () => {
        const antes = mapaSvg.getBoundingClientRect();
        const escala = vb.w / antes.width;
        const cx = vb.x + vb.w / 2,
          cy = vb.y + vb.h / 2;
        const oculto = $('tela-app').classList.toggle('oculto');
        $('tg').setAttribute('aria-label', oculto ? 'Mostrar painel' : 'Esconder painel');
        const depois = mapaSvg.getBoundingClientRect();
        vb.w = escala * depois.width;
        vb.h = escala * depois.height;
        vb.x = cx - vb.w / 2;
        vb.y = cy - vb.h / 2;
        aplicarVB();
      };
      addEventListener('resize', () => {
        if (!$('tela-app').hidden) ajustar();
      });
      document.addEventListener('input', pintarMapa);
      desenharReino(0);

      // ---------- eventos ----------
      $('fechar-modal').onclick = fecharModalTrecho;
      $('modal-trecho').addEventListener('click', (e) => { if (e.target === $('modal-trecho')) fecharModalTrecho(); });
      document.addEventListener('keydown', (e) => { if (e.key === 'Escape' && !$('modal-trecho').hidden) fecharModalTrecho(); });
      $('btn-entrar').onclick = entrar;
      $('btn-criar').onclick = criarConta;
      $('login-senha').onkeydown = $('login-conta').onkeydown = (e) => {
        if (e.key === 'Enter') entrar();
      };
      $('login-confirmar').onkeydown = (e) => {
        if (e.key === 'Enter') criarConta();
      };
      $('btn-sair').onclick = sair;
      $('btn-sair').onkeydown = (e) => {
        if (e.key === 'Enter' || e.key === ' ') sair();
      };
      $('btn-buscar').onclick = buscar;
      $('busca-destino').onkeydown = (e) => {
        if (e.key === 'Enter') buscar();
      };
      $('btn-add-trecho').onclick = adicionarTrecho;
      $('btn-publicar').onclick = publicar;
      $('btn-enviar').onclick = enviarTokens;
      $('btn-avaliar').onclick = enviarAvaliacao;
      $('abas').onclick = (e) => {
        if (e.target.dataset.aba) abrirAba(e.target.dataset.aba);
      };
      $('form-trechos').onclick = (e) => {
        if (e.target.hasAttribute('data-remover')) e.target.closest('.trechoForm').remove();
      };

      // Botões criados dinamicamente
      document.addEventListener('click', (e) => {
        const botao = e.target.closest('button');
        if (!botao) return;
        if (botao.dataset.reservar !== undefined) reservar(+botao.dataset.reservar, botao);
        else if (botao.dataset.detalhesCarona) abrirDetalhesTrecho(botao.dataset.detalhesCarona);
        else if (botao.dataset.concluir) encerrarCarona(botao.dataset.concluir, true, botao);
        else if (botao.dataset.cancelarCarona) encerrarCarona(botao.dataset.cancelarCarona, false, botao);
        else if (botao.dataset.cancelarReserva) cancelarReserva(botao.dataset.cancelarReserva, botao);
        else if (botao.dataset.confirmarViagem) confirmarViagem(botao.dataset.confirmarViagem, botao);
        else if (botao.dataset.cancelarItinerario) cancelarItinerario(botao.dataset.cancelarItinerario, botao);
        else if (botao.dataset.avaliar) {
          if (!$('modal-trecho').hidden) fecharModalTrecho();
          reservaPendenteParaSelecionar = botao.dataset.avaliarReserva || '';
          abrirAba('avaliacoes');
          $('av-nota').focus();
        }
      });

      // Retoma a sessão da aba aberta (a chave derivada fica só no sessionStorage: some ao fechar a aba)
      (async () => {
        carregarServidores();
        try {
          const guardada = JSON.parse(sessionStorage.getItem('vaijunto'));
          sessao =
            guardada && NOME_VALIDO.test(guardada.conta) && chaveValida(guardada.privada || '')
              ? { conta: guardada.conta, privada: guardada.privada }
              : null;
        } catch {
          sessao = null;
        }
        if (sessao) {
          const r = await api('GET', '/api/cliente/eu');
          if (r.ok) return mostrarApp(r.dados);
          sessao = null;
          sessionStorage.removeItem('vaijunto');
        }
        $('login-conta').focus();
      })();
    </script>
  </body>
</html>)HTML";
