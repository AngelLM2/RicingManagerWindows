# A API `rmw` (Luau) — versão 1.1

> [English](../../plugins/api.md)

> Novidades da 1.1: painéis (`w.panel`), `rmw.off`, `rmw.allowed`, `rmw.settings`, `rmw.language`, os provedores `audio.apps` e `clipboard`, as ações `audio.app` e `clipboard.set`. Peça `api = "^1.1"` para usá-las; plugins `^1.0` seguem funcionando.

Scripts são [Luau](https://luau.org) (o Lua tipado do Roblox) rodando no `rmw-plugin-host`. Tudo o que o plugin faz passa pela tabela global `rmw`.

**Tipos.** As definições estão em [`plugins/template/rmw.d.luau`](../../../plugins/template/rmw.d.luau); `mira plugin new` as copia para a pasta do plugin junto com `.luaurc` (modo estrito) e `.vscode/settings.json` para o [luau-lsp](https://github.com/JohnnyMorganz/luau-lsp). Nomes de provedores e ações são conferidos (um erro de digitação vira erro no editor). Os valores dos provedores chegam como `any`: dê o tipo onde você os recebe — `function(cpu: RmwCpu)`, `local battery: RmwBattery? = rmw.provider("battery")`, `w: RmwWidget`. Os testes do projeto conferem todos os exemplos contra esse arquivo, em modo estrito.

## O ambiente

- Bibliotecas do Luau: `string`, `table`, `math`, `utf8`, `bit32`, `buffer`, `coroutine`, `os` (`os.time`, `os.date`, `os.clock`, `os.difftime`). Todas **somente leitura** (`luaL_sandbox`): um plugin não altera `string` nem `table` de ninguém.
- Fora: `loadstring`, `load`, `dofile`, `require`, `getfenv`, `setfenv`, `debug`. Não há `io`, nem arquivos, processos, registro ou rede direta.
- `print(...)` escreve no log do plugin, como `rmw.log`.
- Cada plugin tem a sua VM: globais de um não são vistas por outro.
- O script inteiro roda uma vez ao carregar (até 200 ms); depois, só os callbacks que ele registrou — cada um com **50 ms** no máximo. O que conta é o tempo que o *plugin* usou do processador: num PC ocupado, esperar a vez não é falha. Um callback que passa disso é interrompido (inclusive dentro de `string.find` com padrões patológicos) e conta como falha.
- **Falhas:** um erro num callback é registrado no log com a linha; **3 falhas em 5 minutos** param o plugin (os outros seguem). `mira plugin status` diz por quê; `mira plugin enable <id>` ou "Tentar de novo", na janela, religa. Um plugin que não consegue **começar** é tentado de novo sozinho mais três vezes (2 s, 10 s e 40 s depois).
- Memória: 16 MB por VM. Passar disso é um erro "not enough memory" no script.

## Valores que saem do plugin

O que vai para a barra, para `rmw.storage`, para ações ou para `rmw.json.encode` precisa ser **dado**:

- `nil`, `boolean`, `number` (sem `nan`/`inf`), `string` (UTF-8 válido, até 64 KB);
- tabelas que são **lista** (`{1, 2, 3}`, sem buracos) **ou registro** (`{a = 1}`, chaves de texto) — não as duas coisas;
- até 16 níveis e 10 000 elementos.

Funções, threads, buffers e userdata não saem (é um erro).

## Referência

### Informação

| | |
|---|---|
| `rmw.id: string` | o id do plugin |
| `rmw.version: string` | a versão da API (`"1.1"`) |
| `rmw.language: string` | a língua do Mira: `"en"` ou `"pt-BR"`. Mudou a língua, o plugin recomeça |
| `rmw.allowed(nome): boolean` | se a pessoa deixa o plugin ler esse provedor ou chamar essa ação (pergunta; não é erro) |
| `rmw.settings()` | abre a página deste plugin na janela do Mira. Só em resposta a um clique |
| `rmw.config: {[string]: any}` | as configurações resolvidas: padrão do manifesto ← tabela do plugin no rice (ver [manifesto.md](manifesto.md#de-onde-vêm-os-valores)). Widgets têm a sua em `w.config` |

### Log

| | |
|---|---|
| `rmw.log(...)` | uma linha de informação no log do plugin (`logs\plugins.log`; `mira plugin dev` mostra ao vivo) |
| `rmw.warn(...)` | uma linha de aviso |

Até 1 KB por linha e 50 linhas a cada 10 s por plugin (o excesso é descartado).

### Tempo

| | |
|---|---|
| `rmw.every(ms, fn): number` | chama `fn()` a cada `ms` (≥ 250 ms); devolve o id do timer |
| `rmw.after(ms, fn): number` | chama `fn()` uma vez depois de `ms` (≥ 50 ms) |
| `rmw.cancel(id)` | cancela um timer |

Até 64 timers por plugin; no máximo 24 h. Para algo por widget, use `w:every`/`w:after` (são cancelados quando o widget sai da barra).

### Provedores (ler)

| | |
|---|---|
| `rmw.provider(name): any?` | o valor atual (ou `nil` antes da primeira leitura) |
| `rmw.on(name, fn(value))` | chama `fn` quando o valor **muda** |
| `rmw.off(name)` | deixa de ouvir esse provedor (até outro `rmw.on`): o que ninguém olha não é consultado |

Cada nome precisa estar em `[permissions] providers`. O host só lê o que algum plugin observa (e para quando ninguém mais observa).

| Provedor | Tipo | Valor | Atualiza |
|---|---|---|---|
| `time` | `RmwTime` | `{ unix: number, offset: number }` (minutos em relação ao UTC) | 1 s |
| `system.cpu` | `RmwCpu` | `{ usage: number }` (0–100) | 1 s |
| `system.memory` | `RmwMemory` | `{ usage: number, total: number, available: number }` (% e bytes) | 2 s |
| `network.stats` | `RmwNetwork` | `{ down: number, up: number }` (bytes/s, todas as placas) | 1 s |
| `battery` | `RmwBattery` | `{ present: boolean, percent: number, plugged_in: boolean, charging: boolean }` | 10 s |
| `audio.volume` | `RmwVolume` | `{ device: string, level: number, muted: boolean }` (0–100) | quando muda |
| `study` | `{ total: number, today: number, streak: number, phase: string, running: boolean }`: segundos de foco desde o primeiro dia e hoje, dias seguidos, e em que o cronômetro está. Nunca a matéria. Desde a 1.2 |
| `audio.apps` ⚠ | `{ RmwAudioApp }` | os apps que tocam som: lista de `{ id: number, name, level: number, muted: boolean, playing: boolean }` (0–100; `name` vazio = sons do Windows). O Windows é perguntado várias vezes por segundo enquanto alguém ouve: ouça só com o painel aberto (veja `volume-mixer`) | quando muda |
| `clipboard` ⚠ | `RmwClipboard` | `{ text, at }`: o texto que acabou de ser copiado (até 48 KB). [Regras próprias](#a-área-de-transferência) | quando se copia |
| `monitors` | `{ RmwMonitor }` | lista de `{ name, x, y, width, height, dpi, primary }` | 5 s |
| `virtual-desktops` | `RmwDesktops` | `{ count: number, current: number }` (`current` começa em 1) | 1 s |
| `media` ⚠ | `RmwMedia` | `{ session: boolean, playing: boolean, title, artist, album, app }` | quando muda |
| `windows.list` ⚠ | `{ RmwWindow }` | lista de `{ id: number, title, app, active: boolean, minimized: boolean }`, do topo para o fundo | quando muda (e 1 s) |
| `tray` ⚠ | `{ RmwTrayIcon }` | os ícones da bandeja do sistema: lista de `{ id: number, tip, app, promoted: boolean }` (`promoted`: o Windows o mostra na barra; os outros ficam no excesso); a imagem de um ícone é `"tray:<id>"` | quando muda (vem da barra) |

⚠ = sensível: destacado na instalação.

### Ações (fazer)

| | |
|---|---|
| `rmw.action(name, args?)` | pede uma ação; não espera nem devolve nada (o resultado aparece no log) |

Cada nome precisa estar em `[permissions] actions`.

| Ação | Argumentos | Faz |
|---|---|---|
| `media.control` | `{ command = "toggle" \| "play" \| "pause" \| "next" \| "previous" }` | controla o que está tocando |
| `audio.app` | `{ id = <id>, level = 0..100 }` ou `{ id = <id>, muted = true \| false }` | o volume de um app de `audio.apps` |
| `clipboard.set` | `{ text = "..." }` | copia um texto. Só em resposta a um clique |
| `window.activate` | `{ id = <id> }` | como um botão da barra de tarefas: traz a janela para a frente, ou minimiza se ela já está na frente |
| `window.focus` | `{ id = <id> }` | traz para a frente |
| `window.minimize` | `{ id = <id> }` | minimiza |
| `window.close` ⚠ | `{ id = <id> }` | pede para a janela fechar (como o X: o app pode perguntar) |
| `tray.click` | `{ id = <id>, button = "left" \| "right" \| "double" \| "middle" }` | clica num ícone da bandeja (o app recebe como se fosse na barra; `right` abre o menu dele) |
| `rice.apply` | `{ rice = "<pasta>" }` | aplica um rice **que vem com o plugin** (uma pasta com `rice.toml` dentro da pasta do plugin) |
| `rice.undo` | — ou `{ rice = "<pasta>" }` | desfaz a última troca; com `rice`, tira só o rice **do plugin**, e só se ele ainda é o que está na tela (o que a pessoa pôs depois fica) |
| `wallpaper.next` | — | próxima imagem do slideshow |
| `launch.app` | `{ app = "<id>" }` | abre um app instalado pelo id da lista "Todos os apps" do Iniciar (`mira apps` lista os ids); nunca um caminho ou argumentos |
| `bar.toggle`, `bar.on`, `bar.off` | — | mostra/esconde a barra |
| `appearance.toggle`, `appearance.dark`, `appearance.light` | — | modo escuro/claro |

Ações de janela usam o `id` de `windows.list`, e `tray.click` o de `tray` (as duas precisam da barra rodando). Ações pedidas durante um clique no widget ou uma ação chamada pelo usuário contam como **do usuário**; as que vêm de timers e provedores contam como **automáticas** (as mesmas regras de prioridade das regras do `settings.toml`).

### Ações próprias (`kind = "action"`)

| | |
|---|---|
| `rmw.onaction(name, fn(args))` | responde à ação `name`, declarada em `[[action]]`; `args` é a tabela de quem chamou (ou vazia) |

Quem chama usa `<id>:<name>`: `mira action io.github.voce.foco:toggle`, um `[[hotkey]]` ou uma regra.

### Widgets (`kind = "bar.widget"`)

| | |
|---|---|
| `rmw.widget(fn(w))` | `fn` é chamada para **cada lugar** onde o widget aparece (duas barras = duas chamadas) |
| `w.id: string` | identifica este lugar |
| `w.config` | as configurações deste lugar (padrão ← rice ← a tabela do item na `[[bar]]`) |
| `w:set({ prop = valor, ... })` ou `w:set("prop", valor)` | muda propriedades declaradas em `[widget.properties]`; o tipo é conferido |
| `w:on("callback", fn(...))` | responde a um callback de `[widget.callbacks]`, com os argumentos declarados |
| `w:every(ms, fn)`, `w:after(ms, fn)` | timers deste lugar |
| `w:onclose(fn)` | chamado quando o lugar some (rice trocado, barra desligada) |

As mudanças são enviadas à barra **em lote**, no máximo a cada 250 ms por lugar; a resposta a um clique vai na hora. A barra guarda os últimos valores: se o host reinicia (ou o plugin é recarregado), o widget continua mostrando-os até o script responder. Detalhes do `.slint` em [widgets.md](widgets.md).

### Painel (`[panel]`)

Um clique no widget pode abrir um painel ao lado da barra, nas cores dela. Um por vez, para todos os plugins; fecha com Esc, com um clique fora ou com outro clique no widget. O desenho é outro componente `.slint` ([widgets.md](widgets.md#o-painel)).

| | |
|---|---|
| `w.panel:set({ prop = valor, ... })` | as propriedades de `[panel.properties]`. Com o painel fechado, ficam guardadas no script e vão para a barra quando ele abre |
| `w.panel:on("callback", fn(...))` | responde a um callback de `[panel.callbacks]` |
| `w.panel:open()` | abre. **Só em resposta a um clique** (num timer é erro) |
| `w.panel:close()` | fecha |
| `w.panel:onclose(fn)` | chamado quando fecha, seja por quem for |

Fechado, a barra esquece tudo o que ele mostrava.

### A área de transferência

O que se copia pode ser qualquer coisa, então `clipboard` tem regras que nenhum outro provedor tem:

- quem o pede **não pode** pedir `network` nem `storage`: o manifesto é recusado. O texto não tem como sair do PC nem ir para o disco;
- **só funciona depois que a pessoa liga** o plugin, na janela ou com `mira plugin enable`. Um look que o tenha na barra não o liga. Desligado, `rmw.allowed("clipboard")` é `false`;
- o que foi copiado **antes** não é contado, e o que um gerenciador de senhas marca (`ExcludeClipboardContentFromMonitorProcessing`, `CanIncludeInClipboardHistory` = 0, `Clipboard Viewer Ignore`) nunca é lido;
- nada disso vai para o log. Não escreva o texto com `rmw.log`.

### Armazenamento (`storage = true`)

| | |
|---|---|
| `rmw.storage.get(key): any?` | |
| `rmw.storage.set(key, value)` | `nil` apaga |
| `rmw.storage.remove(key)` | |

Chaves de 1 a 128 bytes; até **1 MB** no total (o `set` que passaria disso é um erro). Gravado em disco pelo host a cada 5 s (se mudou) e ao sair, em `plugin-data\<id>.json`. Apagado junto com o plugin (`mira plugin remove`).

### Rede (`network = [...]`)

| | |
|---|---|
| `rmw.http.get(url, options?, fn(response))` | |
| `rmw.http.post(url, body, options?, fn(response))` | `body`: texto até 64 KB |
| `options.headers` | `{ ["Nome"] = "valor" }`, até 16 |
| `response` (`RmwHttpResponse`) | `{ status: number, ok: boolean, body: string, type: string, error: string? }` |

- Só `https://`, porta 443, para os domínios declarados (`*.example.com` vale para subdomínios). Endereços IP e nomes locais nunca.
- Quem faz a requisição é o host (WinHTTP): **sem redirecionamentos**, sem cookies, sem credenciais do Windows; resposta até **1 MB** (o resto é cortado com erro).
- **Quatro de uma vez, depois uma a cada 10 s** por plugin; a que passar disso é respondida com `error = "too many requests..."` (não é falha do plugin). Até 4 aguardando ao mesmo tempo.
- Cabeçalhos que o host controla (`Host`, `Cookie`, `Content-Length`, `Connection`, `Proxy-*`, `Sec-*`...) não podem ser definidos.

### JSON

| | |
|---|---|
| `rmw.json.encode(value): string` | |
| `rmw.json.decode(text): (any?, string?)` | `nil` e a mensagem quando o texto não é JSON (até 1 MB, 16 níveis, 10 000 elementos) |

## Um widget completo

```lua
--!strict
local widgets: { [string]: RmwWidget } = {}

local function show(w: RmwWidget, cpu: RmwCpu?)
    if cpu then
        w:set({ text = string.format("CPU %d%%", math.floor(cpu.usage + 0.5)) })
    end
end

rmw.widget(function(w)
    widgets[w.id] = w
    show(w, rmw.provider("system.cpu"))
    w:onclose(function()
        widgets[w.id] = nil
    end)
end)

rmw.on("system.cpu", function(cpu: RmwCpu)
    for _, w in widgets do
        show(w, cpu)
    end
end)
```

Mais em [`plugins/examples`](../../../plugins/examples): clima (rede, storage e painel), notas rápidas (um campo num painel), o bichinho (imagens do plugin e `study`), modo foco (um botão, uma ação e um rice dentro do plugin), textos copiados e volume de cada app. Outros menores, cada um para uma coisa, em [`tests/plugins`](../../../tests/plugins).

## Compatibilidade

- `api = "^1.0"` aceita qualquer 1.x. Para usar o que chegou na 1.1, peça `^1.1`.
