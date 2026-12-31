# 20 — Bem perto da referência, com arte nossa (3.1)

Pedido do dono em 2026-12-31, ao ver a 3.0: "deixa bem igual", com a parte de música, qualidade máxima, o personagem
preto opcional, intuitivo, uma experiência diferente da do Windows, e leve no que der, "mas prezando qualidade". E:
"verifique e debug melhor UX de animações, para verificar se tá tudo realmente bom, quando somado tudo junto".

A referência é a mesma do [doc 19](19-plano-looks.md): sensação, composição e comportamento. Nome, gatos, ícones, textos
e cenários são nossos; nenhum arquivo dela entra aqui.

## O que ainda separa os dois

- **Clima:** os cenários dela são pintados, com luz e profundidade. Os nossos são papel recortado.
- **Composição:** widgets dos dois lados da tela, com o meio livre para o cenário. Os nossos ficam numa coluna só.
- **Topo:** um recorte preto grudado na borda, com a capa, o nome da música e as barrinhas. O nosso é uma pílula solta com
  os olhinhos.
- **Música:** a letra acompanha a canção, no widget e no topo.
- **Acabamento:** materiais com nome (vidro, cristal, metal) em vez de "vidro, cor cheia, sem fundo".
- **Troca de look:** tem efeito, e a pessoa escolhe qual.
- **Janela:** quase sem moldura, em vidro escuro, com o menu numa pílula embaixo.

## Etapas

1. **Tudo somado.** Filmar a tela com tudo ligado (barra, ilha, pet, widgets, vídeo de fundo) e olhar quadro a quadro:
   abrir e fechar cada coisa, trocar de look, arrastar, trocar de app. Consertar o que pular, piscar, atrasar ou brigar com
   outra animação. Um só ritmo de movimento para o app inteiro.
2. **O personagem é opcional.** Um interruptor no Início. Desligado: o botão Iniciar vira os quadradinhos (ou um ícone que a
   pessoa escolher), e a ilha em repouso mostra o recorte limpo. O pet e o widget de olhinhos continuam escolhas à parte.
3. **O recorte no topo.** Grudado na borda, com as curvas de fora; a pílula continua como opção. Capa, nome e barrinhas em
   repouso; aberto, ganha a luz da capa ou do cenário.
4. **A letra da música**, sincronizada, no widget e no topo. Vem de um serviço aberto na internet, então nasce desligada, com
   o porquê escrito ao lado: só o nome da música e o do artista saem do PC.
5. **Widgets:** duas colunas nos looks, fotos em polaroid tortas, hábitos em corações, água no coração, contagem em
   pontinhos.
6. **Materiais:** vidro, cristal, fumê, metal, pérola. Valem para os widgets, a dock e a ilha de uma vez.
7. **Cenários pintados**, desenhados por nós: lago, floresta, cidade na chuva, estação, nuvens, neve. Com movimento onde
   couber (chuva, neblina, vaga-lumes), que o `rmw-wallpaper` já sabe fazer.
8. **Troca de look com efeito:** surgir, crescer a partir do mouse, cortina, onda.
9. **A janela** no mesmo material dos widgets, menu em pílula embaixo e cartões grandes de look, com o gato de cada um.
10. **Peso:** parado, nada gasta processador; o que se mexe, se mexe liso. Medido com tudo ligado, a cada etapa.

Fora: mensagens e chamadas de outros apps, baixar vídeos, mural da internet, limpeza do PC.

## Como cada etapa fecha

Compilada e testada nos dois Windows, com fotos e um filme curto. Nada vai para a `main` sem isso.
