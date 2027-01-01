# ADR-0034 — O som do vídeo no wallpaper, e a placa de vídeo

- **Status:** aceito
- **Data:** 2027-01-01
- **Contexto:** ADR-0013 (M6: vídeo sempre mudo, GPU escolhida pelo Windows), pedidos do dono para a 3.4

## O som

1. **Um leitor só para o som** (`rmw::audio`, `openVideoSound`), separado do da imagem. A imagem continua como era, na GPU;
   sem som ligado não existe linha de execução, decodificador nem saída abertos.
2. **As decisões não conhecem o Windows** (`rmw::video`, `Sound.hpp`): quem é ouvido, a volta, os *fades*, acompanhar a
   imagem. São testadas com sons inventados, e o tocador inteiro com uma saída inventada no ritmo de uma de verdade.
3. **A volta** derrete o fim no começo (15 ms) e deixa de fora o silêncio que o codificador põe nas pontas. O começo do
   arquivo fica guardado (0,35 s), para a volta não esperar o decodificador.
4. **Acompanhar a imagem:** ela diz onde está (`PictureClock`). Perto, o som anda até 0,5% mais rápido ou devagar, o que
   não se ouve; longe (mais de 0,1 s), pula com um corte suave. Com `speed`, o som muda de tom junto.
5. **Silêncio:** com a imagem pausada; com tela cheia em qualquer monitor, tela bloqueada ou apagada e economia de
   energia, mesmo que o look mande a imagem continuar; e enquanto outro app toca (`quiet_for_others`, ligado). Outro app:
   uma olhada por segundo nos medidores das sessões, só enquanto o wallpaper tem o que tocar. Um aviso curto não conta.
6. **Chaves:** `mute` já existia e era ignorado: `mute = false` passa a ser "tocar". `volume` e `quiet_for_others` são
   novas, e a 3.3.0 só avisa que não as conhece. O mudo do PC inteiro não é do look: ação `wallpaper.sound` e menu da
   bandeja, guardado pelo core.
7. **Saída:** a padrão do Windows, com um buffer grande (240 ms) enchido poucas vezes por segundo. Trocou, segue a nova.
   Sem nenhuma, espera o Windows avisar (e pergunta uma vez por minuto), com uma linha só no log.

## A placa

1. **Só o `rmw-wallpaper` usa a GPU.** A barra, a janela, os arquivos e os vidros são desenhados pelo processador. A
   escolha vale para ele.
2. **Guardada pelo que não muda** (fabricante, modelo, subsistema, nome, e qual de duas iguais), nunca pelo LUID. Sumiu: o
   Windows decide, e a escolha fica para quando ela voltar.
3. **Trocar não pisca:** a nova começa por cima da antiga, que só sai quando há quadro novo na tela. Nada reinicia.
4. **Monitor em outra placa:** o Windows copia entre elas. Se a superfície não puder ser feita lá, volta para a escolha do
   Windows e a página diz.
5. `<data>\wallpaper\pc.json` leva as duas coisas do PC (mudo e placa) ao worker, que segue o arquivo como segue o plano.

## O que só um PC de verdade prova

Duas placas de verdade (e o monitor ligado na outra), DXVA na placa escolhida, o som ouvido numa placa de som, fones que
entram e saem, e o atraso de caixas Bluetooth.
