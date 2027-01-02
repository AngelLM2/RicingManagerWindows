# Visão técnica

> [English](../architecture.md)

O Mira aplica um *rice* (ajustes e arquivos) no Windows. A janela e a linha de comando falam com o core; os módulos transformam cada parte do rice em mudanças. A barra, o vídeo, as janelas lado a lado e os plugins têm cada um o seu processo: se um para, os outros seguem.

```mermaid
flowchart LR
    UI[Janela / linha de comando] --> Core[Core]
    Core --> Engine[Motor e módulos]
    Engine --> Windows[APIs do Windows]
    Core --> Store[Estado e histórico]
    Core --> Workers[Barra / wallpaper / janelas]
    Core --> Host[Plugins]
```

| Pasta | O que tem |
|---|---|
| [apps/](../../apps/) | os programas: core, linha de comando, janela, arquivos, barra, wallpaper, janelas lado a lado, plugins, parte com administrador |
| [libs/domain/](../../libs/domain/), [libs/engine/](../../libs/engine/) | o que é um rice, e como ele é aplicado e desfeito |
| [libs/modules/](../../libs/modules/), [libs/platform/](../../libs/platform/) | um módulo para cada parte do Windows, e tudo o que chama o Win32 |
| [libs/ipc/](../../libs/ipc/), [libs/client/](../../libs/client/) | como os processos conversam |
| [libs/storage/](../../libs/storage/), [libs/package/](../../libs/package/) | dados no disco, e os pacotes `.rice` e `.rmwp` |
| [libs/plugins/](../../libs/plugins/), [libs/scripting/](../../libs/scripting/) | os plugins e os scripts deles |
| [rices/](../../rices/), [plugins/](../../plugins/) | os looks oficiais, os plugins de exemplo e o modelo de plugin |
| [tests/](../../tests/), [fuzz/](../../fuzz/), [scripts/](../../scripts/) | testes e ferramentas |

## Nomes

O projeto se chamava Ricing Manager. Os programas ainda são `rmw-*.exe` e o namespace em C++ ainda é `rmw`, para as atualizações e os dados de quem já tinha continuarem valendo.

## Aplicar e desfazer

1. O motor anota como cada coisa está antes de mudar.
2. Cada módulo planeja as suas mudanças e aplica.
3. O histórico guarda o que precisa para voltar, um passo ou até o Windows da pessoa.

O que a pessoa muda fora do Mira fica como ela deixou. Uma cópia do Windows original dela fica ao lado da pasta de dados, em `Mira.original.json`.

Nada é injetado em outros programas, e nenhum arquivo do sistema é mudado.

## Testes

Os testes de unidade rodam em qualquer Windows. Os que mudam ajustes de verdade rodam no [Windows Sandbox](../../tests/system/README.md). Os pacotes e os leitores de arquivos têm fuzzing.

O porquê de cada decisão está em [history/adr](../history/adr/).
