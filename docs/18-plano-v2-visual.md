# 18 — Plano do visual novo

O app veste o rice: decisões no [ADR-0027](adr/0027-o-app-veste-o-rice.md), regras de trabalho em
`.claude/skills/visual-novo/SKILL.md`. Feito fora do Windows, em 2026-12-27; por isso cada item diz **como** foi
conferido.

- **Visto:** a janela de verdade (`rmw-settings.exe`) aberta no Wine, ou a tela desenhada pelo renderizador do app.
- **Testado:** teste de unidade que passa.
- **Compilado:** compila para Windows; ninguém viu funcionar ainda.

## O visual

| Item | Estado |
|---|---|
| Início, Rices, Visual (6 páginas), Barra, Janelas, Plugins, Atalhos, Configurações, Diagnóstico, Sobre | visto |
| Cores da janela tiradas de qualquer paleta, com contraste garantido | visto e testado |
| Personagem de frente, com expressões por estado do app | visto |
| Barra de título própria (arrastar, bordas, maximizar) | visto no Wine; layouts do Windows 11, só compilado |
| Botão Iniciar da barra com o rosto do app | visto desenhado sozinho |
| Português: 679 textos, nenhum faltando | visto |
| Nove rices oficiais: imagens e ícone | imagens vistas (desenhadas no Mac com o mesmo código) |
| Nove rices oficiais: vídeos em laço e cursores pelo Direct2D | só compilado |

Nenhuma função da janela antiga se perdeu: `python3 tools/preview/coverage.py a0a1c2e`.

## Bugs corrigidos

| Onde | O que acontecia | Prova |
|---|---|---|
| Desfazer | Um rice só de barras não entrava no histórico: desfazer tirava o anterior | testado |
| Restaurar só um módulo | Apagava também barras, vídeo e agenda, e o aviso de "falta restaurar" | testado |
| Restaurar o original | Se o núcleo caísse no meio, a barra e a agenda do rice voltavam | compilado |
| Restaurar ícones e sons | Atalho ou evento surgido depois do primeiro rice ficava com o nosso | testado (ícones) |
| Voltar à entrada mais antiga do histórico | A limpeza podia apagar o vídeo que ela ia usar | compilado |
| Aplicar | Vídeo do rice novo com problema: o do anterior continuava por cima | compilado |
| Agenda e barras | Uma troca na fila era aplicada por cima de uma restauração | compilado |
| Rice com o mesmo programa ou tipo escrito duas vezes | Salvava um arquivo que não abria mais | testado |
| Editor da barra | Com um estilo pronto, mudanças se perdiam ou caíam no widget errado | testado |
| Editor da barra | "Mover para depois" pulava duas casas | testado |
| Testar um rice | Dava para aplicar outro, e o fim do teste o tirava; fechar cedo deixava o rice | compilado |
| Opção de plugin | A primeira da lista não podia ser escolhida | compilado |
| Partículas | Digitar a quantidade parava no primeiro número | compilado |
| Volume na barra | Continuava no aparelho antigo depois de ligar um fone | compilado |
| Janelas lado a lado | App lento ganhava um tamanho mínimo falso e ocupava a tela | compilado |
| Janelas lado a lado | Não dava para arrastar para um monitor de outra escala | testado (a decisão) |
| Janelas lado a lado | Monitor que dormia voltava sem as janelas dele | testado |
| Janelas lado a lado | Janela maximizada voltava sem o tamanho normal | compilado |
| Janelas, estilo Mac | Monitor ligado com outra área à mostra ficava de fora | compilado |
| Barra que se esconde | Às vezes ficava para fora | compilado |
| Tecla Win | Depois de Win+L, o primeiro toque abria o Iniciar do Windows | testado (a decisão) |
| Wallpaper vivo | Uma falha da placa de vídeo podia deixá-lo desligado | compilado |
| Instalador | "Sobre" citava uma pasta de licenças que não existia | compilado |

## Achado e deixado como está

Dependem de uma decisão do dono ou de ver no Windows:

1. **Original x escolha nova.** Com um rice aplicado, a pessoa troca o som ou a tela de bloqueio e aplica outro rice:
   "Voltar ao meu Windows" traz o valor antigo. Trocar o original aqui arrisca guardar o do rice como se fosse dela.
2. **Regras por horário** não rodam se o PC acordou depois da hora. Rodar atrasado pode surpreender.
3. **Barra sobre jogo em tela cheia** se ela for refeita durante o jogo. Corrigir às cegas arrisca a barra sumir.
4. **`desktop.ini` em ANSI**: nome de usuário fora da página de código pode quebrar o ícone de pastas.

## Falta conferir no Windows

- [ ] `cmake --build --preset release` e todos os testes. No Wine, 5 testes de unidade e 10 dos 11 do supervisor
      falham (links, pipes, vigiar pastas, wallpaper e iniciar processos); nenhum desses módulos mudou, mas só o
      Windows confirma. `PluginTypesTests` não foi compilado.
- [ ] O alvo `rices`: imagens, vídeos e cursores.
- [ ] Aplicar, testar, desfazer e restaurar cada rice; a barra de cada um (`installer-tests.ps1`, `break-tests.ps1`).
- [ ] Miniaturas e a prévia grande no Início; escalas de 125%, 150% e 200%; dois monitores com escalas diferentes.
- [ ] Barra de título: layouts ao apontar para maximizar, menu do botão direito, barra do Windows que se esconde.
- [ ] Fone ligado e desligado com a barra aberta.
- [ ] Narrador e só teclado, página por página.

Quem já tem os rices oficiais fica com os antigos (o instalador nunca troca um rice da biblioteca): apague a pasta do
antigo e instale de novo.
