# 18 — Plano do visual novo

O app veste o rice: decisões no [ADR-0027](adr/0027-o-app-veste-o-rice.md), regras de trabalho em
`.claude/skills/visual-novo/SKILL.md`. Feito num Mac em 2026-12-27 e conferido no **Windows 11 25H2 de verdade** em
2026-12-30, em máquinas descartáveis do GitHub (o app instalado, os rices aplicados, a janela usada pelo Narrador).

- **Visto:** funcionando no Windows 11, com foto.
- **Testado:** um teste automático cobre.
- **Compilado:** compila e o app funciona com a mudança; o caso em si ainda não foi provocado.

## O visual

| Item | Estado |
|---|---|
| Início, Rices, Visual (6 páginas), Barra, Janelas, Plugins, Atalhos, Configurações, Diagnóstico, Sobre | visto |
| Cores da janela tiradas de qualquer paleta, com contraste garantido | visto e testado |
| Personagem de frente, com expressões por estado do app | visto |
| Barra de título própria | vista; os layouts ao apontar para maximizar, só compilado |
| Botão Iniciar da barra com o rosto do app | visto |
| Português: 696 textos, nenhum faltando | visto |
| Nove rices oficiais: imagens, cursores, cores e barra | visto, os nove |
| Vídeos em laço dos rices | gerados; tocar, só num PC com placa de vídeo |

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

## Bugs que só o Windows mostrou (2026-12-30)

| Onde | O que acontecia | Prova |
|---|---|---|
| Barra | Refazia a si mesma a cada 1,6 s, para sempre: seguia o `space.json` que ela mesma grava. CPU, memória e cliques perdidos. Desde 2026-10-13 | testado |
| Barra | Depois de reiniciar o Explorer, as janelas paravam 48 px antes dela | testado |
| Barra redonda com desfoque | Cantos quadrados, ou pretos. Acima de 8 px de raio ela fica sem o desfoque do Windows | visto |
| Páginas Visual e Barra | Transparentes num rice sem barra (todo rice novo) | testado |
| Voltar ao original | A cor de destaque na barra de tarefas se perdia no Windows 11 25H2 | testado |
| Miniaturas | Com "sempre mostrar ícones" no Windows, aparecia o ícone do arquivo no lugar da imagem | visto |
| Página Cursores | Folhas em branco e nomes em inglês | visto |
| Início sem rice | Botões cortados | corrigido; a foto final saiu coberta por um aviso da máquina |
| Compilação | `Desktop.cpp` não compilava no MSVC | testado |

## Achado e deixado como está

Dependem de uma decisão do dono ou de ver no Windows:

1. **Original x escolha nova.** Com um rice aplicado, a pessoa troca o som ou a tela de bloqueio e aplica outro rice:
   "Voltar ao meu Windows" traz o valor antigo. Trocar o original aqui arrisca guardar o do rice como se fosse dela.
2. **Regras por horário** não rodam se o PC acordou depois da hora. Rodar atrasado pode surpreender.
3. **Barra sobre jogo em tela cheia** se ela for refeita durante o jogo. Corrigir às cegas arrisca a barra sumir.
4. **`desktop.ini` em ANSI**: nome de usuário fora da página de código pode quebrar o ícone de pastas.

5. **`rmw restore --original --keep-changes`** mantém a imagem que a pessoa escolheu, mas o Windows passa a chamá-la
   pelo nome da cópia dele (`TranscodedWallpaper`). A imagem é a mesma. Só pela linha de comando.
6. **`rmw` fora do `PATH`:** depois de instalar, `rmw plugin new` só funciona de dentro da pasta do programa.

## Placar no Windows

Com as barras novas ([ADR-0028](adr/0028-as-barras-da-proposta.md)), em 2026-12-30.

Windows Server 2025 x64 (o mesmo sistema do 24H2): unidade 502 de 502, barra 64 de 64, bandeja 51 de 51, sistema 131 de
131, janelas lado a lado 92 de 92, quebra 77 de 77, a janela do app 54 de 55. Windows 11 25H2 ARM (emulando x64): sistema
130 de 131, instalador 51 de 53, bandeja 51 de 51, pacotes 35 de 35, plugins 41 de 43. Restauração fiel: 40 de 41 nos
dois.

Fora o item 5 acima, o que falhou é da máquina: sem placa de vídeo, com internet (uma bateria esperava sem), emulação
mais lenta e com mais memória, e avisos do Windows por cima da tela.

| Medida (release, x64) | Valor |
|---|---|
| Janela do app: abrir / memória depois de todas as páginas | 0,1 s / 19,5 MB |
| Barra: memória / CPU parada | 17,5 MB / 0,2% |

AddressSanitizer: 494 de 495, nenhum erro de memória; o que falha é tempo (a trava de 50 ms do plugin chega antes da de
16 MB).

## Windows 10

Medido em 2026-12-31 no Windows Server 2022 x64 (compilação 20348, o Explorer e a barra do Windows 10), decisões no
[ADR-0029](adr/0029-windows-10.md): sistema 131 de 131, janelas lado a lado 92 de 92, quebra 77 de 77, barra 63 de 64,
bandeja 50 de 51, a janela do app 54 de 55, instalador 51 de 53, plugins 42 de 43, pacotes 33 de 35, restauração 40 de 41.
O que falhou é da máquina (sem placa de vídeo, sem o serviço de mídia do Windows, avisos por cima) ou do próprio teste.
Falta um PC com Windows 10.

## Falta conferir num PC de verdade

- [ ] Wallpaper em vídeo e partículas: as máquinas de teste não têm placa de vídeo.
- [ ] Dois monitores, com escalas diferentes; monitor que dorme e volta.
- [ ] Fone ligado e desligado com a barra aberta.
- [ ] Jogo em tela cheia.
- [ ] Layouts do Windows 11 ao apontar para maximizar.
- [ ] Bandeja com os apps de todo dia (Discord, Steam...).

Quem já tem os rices oficiais fica com os antigos (o instalador nunca troca um rice da biblioteca): apague a pasta do
antigo e instale de novo.
