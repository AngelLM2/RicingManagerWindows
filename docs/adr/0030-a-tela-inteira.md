# ADR-0030 — A tela inteira, mudada na própria tela

- **Data:** 2026-12-31
- **Estado:** aceita
- **Contexto:** o dono usou a 2.0 e achou a janela bonita, mas confusa: muitos números, muitos controles. Pediu para mexer direto no que vê, widgets na área de trabalho, cursores coloridos, um bichinho e uma ilha no topo ([doc 19](../19-plano-looks.md)).

## Decisões

1. **Widgets, pet e ilha moram no `rmw-bar`**, não num processo novo como o doc 19 previa. Eles usam a mesma janela em camadas, o mesmo relógio de quadros, as mesmas fontes e o mesmo plano (`bars.json`). Um processo a mais custaria uns 12 MB e um segundo laço para acompanhar o mesmo arquivo. O supervisor já devolve a barra do Windows se ele cair.
2. **O plano tem partes, e cada parte tem dono.** `[[bar]]`, `[[widget]]`, `[pet]` e `[island]` de um rice só trocam o que ele menciona; o resto fica do rice anterior (`bar::after`). `[desk] none = ["pet"]` diz que o rice não quer nenhum.
3. **Editar na tela grava só o que mudou.** "Personalizar" (`Customizer`) tira uma foto de cada widget da barra, e a pessoa arrasta as fotos: a barra de verdade é refeita uma vez, ao soltar. `bar::writeChange` escreve no `rice.toml` só as chaves mudadas, e uma cor da paleta pelo nome dela.
4. **Um plano que chega logo depois de uma edição espera 1,5 s.** O core ainda pode estar escrevendo o plano da edição anterior; aplicá-lo faria a barra voltar e ir de novo.
5. **Vidro feito por nós:** o papel de parede é desfocado uma vez por monitor (`Backdrop`), e cada peça mostra o pedaço atrás dela. Vale para widgets e para barras de canto redondo, onde o acrílico do Windows fica quadrado (ADR-0029), e não custa nada parado.
6. **Cursores desenhados pelo app** (`CursorArt`): `[cursors] style`, um de doze, com `fill`, `outline` e `accent` da paleta. São contas puras: os mesmos bytes em qualquer PC, sem arquivo no rice. Os rices oficiais passaram a usar isso. Na janela, o ponteiro do rice aplicado muda a cada clique (`rice.apply` com `only = "cursors"` e `quiet`, sem uma entrada no histórico por cor testada).
7. **A troca de um visual inteiro é uma só** (`platform::Veil`): a tela de antes fica por cima enquanto tudo muda por baixo e some em meio segundo. O mouse passa por ela, ela dura no máximo 2,4 s e não aparece com jogo em tela cheia nem com as animações do Windows desligadas.
8. **O que é da pessoa fica fora do rice:** hábitos, tarefas, notas, cidade, fotos e a prateleira de arquivos estão em `<dados>\widgets.json`. Um rice compartilhado não leva nada disso.
9. **Internet só com o widget de clima na tela:** open-meteo.com, com o lugar que a pessoa escreveu, arredondado para dois decimais.
10. **Rices oficiais são atualizados** pelo instalador quando ninguém mexeu neles (o hash do `rice.toml` é o que foi entregue). Um rice editado é da pessoa e fica.
11. **Cada parte de um visual desliga sozinha** (`domain::lookParts`, `part.set`, `rmw part`): barra, widgets, pet, ilha, wallpaper, cursores, cores, janelas dos apps, ícones, sons e tela de bloqueio. O dono não conseguia tirar só a barra. A escolha é da pessoa, não do rice: fica no `state.db` e vale para os próximos. O que é do Windows volta como era no primeiro dia (a mesma restauração por módulo); o que é nosso continua no plano, marcado como desligado, para voltar na hora e para a edição na tela não apagar o que não se vê. "Voltar ao meu Windows" religa tudo para o próximo visual. `bar.off` (o atalho de emergência) continua valendo só até o próximo visual.
12. **O gato detalhado é um corpo, não uma folha de quadros** (`PetCat`): cada parte (cabeça, pata, pedaço do rabo) é uma forma redonda numa pose, e cada pixel tira a luz, a listra e o contorno da forma onde cai. Assim o passo, a respiração e o carinho têm quantos quadros precisar, em oito pelos e em qualquer escala. O gato em pixels grandes continua, como `kind = "mini"`.

13. **Os widgets não pertencem à janela da área de trabalho do Explorer.** Com ela de dona, ficavam no lugar sozinhos, mas janelas de dois programas ligadas assim dividem a fila do mouse: no Windows 10, de vez em quando, a barra, os menus e a ilha paravam de ouvir cliques. Agora cada widget volta para logo acima dos ícones quando outra janela vem para a frente ou é minimizada (`DeskWindow::settle`), o que também os mantém com o Win+D: logo depois da janela que está acima dos ícones, e não "no topo", que para um programa fora da frente o Windows entende como "abaixo de quem está na frente", a própria área de trabalho.
14. **Um visual entra como uma mudança só, também no tempo** (`platform::Settling`): o Explorer termina um tema e um papel de parede depois de responder, e o que ele escreve atrasado precisa ser devolvido (ADR-0022). Essa espera era feita por cada parte (3,2 s parados em cada troca); agora é uma, no fim, e a barra, os widgets e o vídeo entram antes dela, com a última parte do Windows. Restaurar continua esperando por cada parte.

## Consequências

- O limite de memória do `rmw-bar` subiu para 320 MB: é uma rede contra vazamento, e fotos e vidro pesam.
- A janela de configurações não tem mais um editor completo na frente: "Editar na tela" é o caminho, e os números ficam em "Mais opções".
- Um tipo novo de widget é um nome em `deskWidgetKinds()`, um rosto em `desk.slint` e um `DeskFeed`.
- O teste `screen` (`tests/system/sandbox/screen-tests.ps1`) usa tudo com um mouse de verdade.
