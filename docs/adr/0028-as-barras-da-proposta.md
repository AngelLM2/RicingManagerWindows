# ADR-0028 — As barras como na proposta

- **Data:** 2026-12-30
- **Estado:** aceita
- **Contexto:** o dono viu fotos das barras no Windows: o nome das janelas era o caminho do programa, a rede mostrava KB/s com um globo, a bandeja e o relógio destoavam. Pediu barras muito parecidas com as da proposta visual.

## Decisões

1. **Os widgets foram reescritos** em `apps/bar/ui/widgets.slint`, com as medidas da proposta: um "azulejo" de `espessura - 10` (20 a 40 px) com canto de 30%, ícone de 62% dele, números de 12 px, hora em 14 px. A fonte é a Onest, a mesma da janela do app.
2. **Janela é o app, não o título.** O nome vem do Iniciar (`shell:AppsFolder`), depois da descrição do executável, depois do nome do arquivo. Só a janela da frente mostra o nome; o título fica na dica.
3. **Ícones de uma cor só.** Os programas que todo mundo conhece têm um ícone de linha (`AppLook.cpp`); os outros usam o próprio, reduzido a uma cor. Dois apps nunca mostram o mesmo ícone de linha: o segundo mostra o dele. `icons = "color"` volta aos originais, e um ícone do rice (`[icons.apps]`) aparece como o rice o desenhou.
4. **Rede é só um ícone**, Wi-Fi, cabo ou sem rede, pelo adaptador que tem saída. A velocidade só com `label = true` ou `format`. O clique abre as redes do Windows.
5. **A bandeja é uma seta que abre um painel** com os apps em segundo plano e o nome do que está sob o mouse. Substitui a fileira que deslizava dentro da barra (ADR-0018, v1.8). `show = "promoted"` e `show = "all"` deixam ícones na barra.
6. **A cor de destaque é a do rice, exata.** Antes era sempre clareada em barra escura; agora só se afasta quando sumiria no fundo. O que se lê sobre ela (`on`) é um tom muito escuro dela mesma, ou branco.
7. **O desenho vai dentro do programa:** `cmake/RmwEmbed.cmake` junta os `.slint`, os ícones e a fonte num arquivo C++. O `tools/preview/BarPreview.cpp` desenha as mesmas fontes em qualquer sistema, para comparar com a proposta.

## Consequências

- Os rices de antes continuam valendo: nenhuma chave saiu. O que muda sem pedir é o padrão: rede sem velocidade, volume com número, relógio com data, bandeja no painel.
- Um ícone de linha novo é um `.svg` em `apps/bar/ui/icons` e uma linha em `RmwIcons.named`.
- O ícone de um app é pedido ao Shell só quando aparece, no tamanho exato em que é desenhado.
