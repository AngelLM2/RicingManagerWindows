# 21 — Do seu jeito (3.2)

Pedido do dono em 2026-12-31, depois de usar a 3.1. O que ele contou, a causa de cada coisa e o que foi feito.

| O que ele viu | A causa | O que mudou |
|---|---|---|
| O gato dormindo tem dois rabos e é gordo | Deitado, o rabo cruzava a frente inteira, e sentado ele ficava do outro lado; o corpo tinha quase o dobro da largura | Ele se deita, enrolado e do tamanho dele, com o rabo sempre do mesmo lado (os dois gatos) |
| Não dá para ouvir o som do Windows | O botão ficava desligado quando o som não era do look | Toca o que a pessoa ouviria: o arquivo, o pacote ou o som do Windows |
| Só há metades | Cinco arranjos, e o de fábrica divide ao meio | Onze: iguais, principal, no meio, em cima, colunas, linhas, sanfona, uma só, metades, livre e o que a pessoa desenhar |
| "Não consigo organizar do jeito que eu quero" | Puxar a borda de uma janela a devolvia para o lugar | A borda puxada fica, e a vizinha acompanha na hora; solta ao lado de outra, a janela vai para lá, e uma folha mostra onde |
| "Primeiro vem como o app era antes, depois diminui" | A janela nova aparecia onde o app queria, encolhia no caminho e crescia num pulo no fim | Ela já nasce no lugar; as outras abrem espaço com as quatro bordas juntas |
| Apps que só funcionam com o mouse em cima | O que se pede de fora para uma janela espera na fila dela, e há apps que só acordam com o mouse ou uma mensagem | Cada pedido acorda o app, e a janela se redesenha inteira ao chegar |
| Mover os ícones da barra, esticar a barra | A dock era uma peça só na edição; só a espessura se puxava | Cada app é uma peça e vai para qualquer lugar; a barra estica pelas pontas, anda pela borda e se afasta dela |

O que é novo:

- **Pacotes de sons** (`SoundArt`) e **de ícones** (`IconArt`), feitos por código, na cor do look.
- **Widgets na tela de bloqueio**, como parte da foto ([ADR-0032](adr/0032-tela-de-bloqueio-com-widgets.md)).
- **Atualização sozinha** pelo GitHub, sem servidor ([ADR-0031](adr/0031-atualizacoes.md)).
- **Aero Morning**, o look Frutiger Aero, e o material com brilho que ele usa.

## Dentro do Explorador

Testado no Windows 10 e no 11: sem administrador, mudam os ícones da área de trabalho, das seis pastas da pessoa, dos
discos e dos tipos de arquivo. O ícone de *toda* pasta só muda para o PC inteiro, com administrador (o modo avançado, que
o pacote também usa). O fundo e os botões do Explorador não mudam de fora: seria preciso pôr código nosso dentro dele, o
que o app não faz.
