# ADR-0032 — Widgets na tela de bloqueio, desenhados na foto

- **Data:** 2026-12-31
- **Estado:** aceita (compilação e suíte `lockscreen` ainda por rodar no Windows)
- **Contexto:** o dono pediu coisas legais na tela de bloqueio, "widgets", e perguntou se isso seria vulnerável. O Windows não deixa um programa comum rodar nada ali, e não vamos tentar. O que já podemos trocar é a foto ([ADR-0021](0021-m14-cara-de-outro-sistema.md)).

## Decisões

1. **Os widgets são parte da foto.** `[lockscreen] widgets = ["calendar", "weather", "moon", "countdown", "photos"]` e `side = "left" | "right"` (o padrão é a direita). Nada roda, nada se clica. Desligado se o rice não pedir.
2. **O que não entra:** relógio (o do Windows já está ali), notas, tarefas e hábitos (são particulares), música e medidores do PC (ficam velhos em um minuto). Com o Destaque do Windows também não: ele troca a foto sozinho, e o parser recusa os dois juntos.
3. **Onde ficam** (`bar::lockPlaces`, função pura): uma coluna no lado escolhido, no meio da altura livre, até 1,4 vez o tamanho da área de trabalho; dois pequenos dividem uma linha. Ela desvia do relógio (no alto, ao meio, no Windows 11; embaixo, à esquerda, no 10) e da faixa de baixo. Se não couber, diminui; se ainda não couber, os últimos ficam de fora.
4. **Sobre qual foto:** a do rice; sem ela, o papel de parede do monitor principal, se o rice tiver um; sem os dois, a foto da própria pessoa.
5. **Quem desenha é o `rmw-bar`** (`LockWidgets`), fora da tela, com os mesmos componentes, fontes de dados e materiais da área de trabalho (`DeskCard`). Os cartões só existem enquanto a foto é feita. Um widget sem nada a mostrar (sem cidade, sem internet, sem fotos) fica de fora.
6. **Quem aplica é o core.** O `rmw-bar` grava `<dados>\bar\lockscreen.jpg` e pede `lockscreen.drawn`. O pedido não leva caminho: o core lê só esse arquivo, confere o tamanho e o aplica com `applyFields`, como uma página de slideshow. Não há entrada no histórico, e o desenho anterior sai do armazém.
7. **A foto da pessoa:**
   - Um rice com widgets e sem foto aplica `picture = {"keep": true}`: nada muda na hora, mas o campo passa a ser nosso e o que havia fica guardado como original. Desfazer e restaurar seguem o contrato de sempre.
   - O campo aplicado passa a ser o desenho, então ele não é tomado por mudança da pessoa. Se ela escolher outra foto no Windows, o core vê, larga o campo e para de desenhar.
   - Desligar a parte, tirar os widgets do rice, desfazer ou restaurar devolve a foto de antes (e o Destaque, se estava ligado). Se o plano perde os widgets por outro caminho, `giveLockScreenBack` a devolve do mesmo jeito.
8. **Quando desenha de novo:** visual aplicado, dia novo, foto, cidade ou contagem trocadas, monitor ou escala trocados. O clima é visto uma vez por hora e só vira foto nova se mudou de verdade ou passou de três horas. Com jogo em tela cheia, espera; com a economia de bateria, só desenha o que a pessoa acabou de mudar.

## Por que não é uma vulnerabilidade

A tela de bloqueio recebe uma imagem JPEG pela API pública do Windows, como quando alguém escolhe uma foto nas Configurações. Não há processo, janela, clique nem tecla nossos ali, e nada muda na senha ou na entrada. O que se expõe é o que está desenhado: quem ligar o PC vê, e a página diz isso.

**O que recusamos:** rodar código na tela de bloqueio ou de entrada, provedores de credenciais, injetar no `LockApp`, políticas de `HKLM` (`PersonalizationCSP`) e mostrar conteúdo particular.

## Desde a 3.3: cada um onde a pessoa quiser

`[lockscreen] places = { moon = [0.12, 0.5] }` diz onde é o meio de cada um, em partes da foto (0 a 1), e vale em
qualquer monitor. Na janela, arrasta-se no desenho da tela. `bar::lockLayout` põe ali, ou no lugar livre mais perto que
não fique sob o relógio do Windows, a faixa de baixo nem outro cartão; os que não têm lugar continuam na coluna.

## Consequências

- A foto é a de quando foi feita: um PC que dormiu a noite toda mostra o dia anterior até o `rmw-bar` acordar.
- As áreas reservadas ao Windows são estimativas com folga; só o Windows de verdade confirma.
- Um rice só com widgets na tela de bloqueio mantém o `rmw-bar` rodando.
- O histórico pode guardar um desenho por entrada, no limite de sempre (20).
