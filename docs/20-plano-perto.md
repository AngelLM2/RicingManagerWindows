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

## Como ficou

As dez etapas estão feitas. O que mudou em relação ao plano:

- **A ilha mora na barra.** Com uma barra em cima e o meio dela vazio, a ilha ocupa esse lugar: recortada da borda numa
  barra colada nela, uma pílula preta dentro de uma que flutua. Os looks Fjord Frost e Ember Pulse já vêm assim, e a barra
  "Fininha" também. Embaixo de outra barra ela continua sendo uma pílula, e sai do caminho enquanto a barra é editada.
- **O gato tem três tamanhos**, no menu dele, no painel na tela e na janela. O médio é o de fábrica.
- **Menos números:** o volume e a bateria são só o desenho; o número aparece embaixo do mouse, ao girar a rodinha ou quando a
  carga está acabando. A lista de volumes da ilha não tem mais porcentagem.

O filme com tudo ligado, quadro a quadro, e duas revisões independentes acharam estes defeitos, todos corrigidos:

- A barra nova aparecia por um quadro **por cima** da cobertura da troca de look. Agora toda janela nossa que nasce durante
  a troca nasce por baixo dela (`platform::placeOver`).
- Num PC lento a cobertura ia embora antes de o look novo estar pronto, e ele aparecia em pedaços. Agora ela espera.
- No Windows 10, a beirada da barra do sistema aparecia durante a troca. A cobertura a mantém escondida (por um instante,
  ao ir do escuro para o claro, ainda pode aparecer uma linha de um ponto na borda: é o Explorer que a mostra).
- As frases da letra trocavam de uma vez, sem a animação delas, e o mesmo valia para as fotos: o começo do movimento passava
  entre dois desenhos da tela (teste `BarMotion`).
- A ilha ficava vazia por um instante ao abrir; o conteúdo novo entra enquanto o antigo sai.
- A letra guardava a versão da primeira duração vista; agora escolhe pela duração de agora. Uma frase comprida ocupa duas
  linhas em vez de ser cortada.
- Mexer em qualquer coisa na página da barra transformava os materiais novos em mica.
- A foto de um look editado continuava sendo a do look original.
- Ao restaurar o Windows, a cor de destaque do look às vezes ficava para trás (o próprio Windows esquecia de trocá-la).
- Recortar as fotos da janela custava o dobro do que precisava.

**Peso**, medido num Windows 11 com barra, Iniciar, seis widgets, ilha, letra e gato: de 1% a 4% de um núcleo com
música tocando e as animações ligadas, e a barra entre 95 e 115 MB (o teto dela é 320). Trocar de look muitas vezes não
acumula memória.

**Sem teste:** wallpaper em vídeo e partículas (as máquinas de teste não têm placa de vídeo), dois monitores e bateria. No
Windows 10 das máquinas de teste não há o serviço de mídia, então a música foi conferida no 11.
