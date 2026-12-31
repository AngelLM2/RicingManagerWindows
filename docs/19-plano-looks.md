# 19 — Looks: a área de trabalho inteira

Pedido do dono em 2026-12-31, depois de usar a 2.0 e a branch `windows-10` no PC: "a UI está muito bonita, mas está
confuso de como mexer". Referência de sensação (não de arte): o Windrobe, um app pago. **Nada dele é copiado**: nome,
gato, ícones, papéis de parede e textos são nossos.

O que faz a referência ser boa, e que vale aqui:

- Quase nenhum número: escolhe-se clicando no que se vê.
- Um *look* troca tudo de uma vez: papel de parede, vidro, widgets, dock, cursor e bichinho.
- Vidro na cor do papel de parede; ícones coloridos de verdade na dock; relógio em pontinhos.
- Uma ilha no topo que abre ao passar o mouse: música, volume por app, timer, tarefas, arquivos.

## Queixas e causas

| Queixa | Causa | Etapa |
|---|---|---|
| O botão e a tecla do Windows abrem o Iniciar dele | nenhum rice liga o nosso; a tecla vem desligada | 1 |
| Texto serrilhado | `MenuWindow` desenha sem superamostragem; dicas são as do Windows | 1 |
| A bandeja às vezes não abre, não fecha | só fecha ao perder um foco que o Windows pode não dar; 300 ms de cliques ignorados | 1 |
| A barra em cima atrapalha o seletor de janelas | fica sempre por cima, menos de tela cheia | 1 |
| Ícones dos apps errados | ícone de linha é o padrão | 1 |
| Troca de app sem fluidez | cada azulejo acende e apaga sozinho; nada desliza | 1 |
| Confuso de mexer na barra | uns 25 controles, muitos números | 2 |

## Etapas

As cinco foram feitas em 2026-12-31 (v3.0.0). O que ficou de fora está no fim da lista.

1. **Consertar** o que está na tabela, e o que a revisão achar.
2. **Editar na própria barra:** arrastar itens, puxar a borda, levar para outro lado da tela, estilos e cores por
   imagem. Os números ficam em "Avançado".
3. **Widgets na área de trabalho**, em vidro: relógio, data, música, fotos, clima, contagem, hábitos, água, lua, sistema,
   bloco de notas. Arrumados arrastando, com encaixe.
4. **Looks completos:** um clique, com transição. Cursores coloridos. O bichinho anda em cima da barra: o dos olhos e
   gatos nossos. Cores sugeridas do papel de parede; a pessoa escolhe.
5. **Ilha no topo:** música, volume por app, timer, tarefas, prateleira de arquivos.

Fora agora: a parte de janelas lado a lado, o kit de otimização do Windows, mensagens e chamadas de outros apps, letras
de música, baixar vídeos.

## Decisões de construção

- **Widgets, bichinho e ilha no próprio `rmw-bar`** (o plano era um processo novo; por que mudou:
  [ADR-0030](adr/0030-a-tela-inteira.md)).
- **Vidro sem o acrílico do Windows:** o papel de parede desfocado uma vez, e cada peça mostra o pedaço atrás dela.
  Funciona com qualquer canto e no Windows 10, e não custa nada parado.
- **Quem edita grava o `rice.toml`** do rice aplicado, só as chaves que mudaram. O core já acompanha o arquivo e refaz o
  plano. Se o plano novo é igual ao que está na tela, nada é refeito.
- **Conteúdo pessoal fora do rice:** hábitos, água, contagem, tarefas, cidade e fotos ficam em `<dados>\widgets.json`. O
  rice diz quais widgets existem e onde ficam.
