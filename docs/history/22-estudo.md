# 22. Estudo: o cronômetro, o Toggl e o Discord

Um cronômetro de foco e pausa que é do programa, não de um look: aparece na ilha, na área de trabalho (widget
`study`) e em **Configurações → Estudo**, e sabe o que a pessoa estudou.

## Quem faz o quê

| Parte | Onde | O quê |
|---|---|---|
| Regras | `libs/study` | o cronômetro, as matérias e o diário, os pedidos ao Toggl e as respostas dele, o que o Discord mostra. Sem Windows, com testes que também rodam fora dele |
| Serviço | `apps/core/src/Study.cpp` | marca o tempo, guarda, fala com o Toggl e com o Discord |
| Tela | `StudyLink`, `Island`, `DeskFeeds` (barra); `StudyPage` (configurações) | mostra e pede |

O núcleo diz à barra o que mudou (`study` no plano) e mais nada: quem mostra conta os segundos sozinho. Parado,
ninguém acorda por causa dele.

## O que vale como estudo

- Uma pausa não conta; pausar e continuar faz dois trechos do mesmo foco.
- O PC dormiu ou desligou: o foco para no último momento em que se sabe que corria.
- Menos de vinte segundos foi clique errado: não fica no diário nem vai para o Toggl.
- O dia de um trecho é o do relógio local quando ele começou.

## Onde fica

- `study.json`: matérias, diário, tempos, textos do Discord. É da pessoa: não entra em look nem em pacote.
- `study-now.json`: o que corre agora, pequeno, para quando o PC desliga.
- A chave do Toggl: no cofre do Windows (Gerenciador de Credenciais), só nesta conta e neste PC. Nunca em arquivo
  nosso, nem no log.

## Toggl Track

Conexão oficial (API v9, chave da própria pessoa). Cada trecho custa dois pedidos: um quando começa, um quando
acaba. Uma conta gratuita tem poucos por hora, e isso basta.

Sem internet, o trecho espera e vai depois, inteiro. Se um pedido pode ter chegado e a resposta não veio, ele é
procurado lá antes de ir de novo: nunca conta duas vezes. Apagado lá pela pessoa, não volta.

## Discord

O Discord aberto no PC é avisado por um canal local dele. Nada de senha, conta ou bot, e nada é lido de lá. A pessoa
escreve as duas linhas para três momentos (estudando, na pausa, no resto do dia), escolhe como começa (Jogando,
Ouvindo, Assistindo, Competindo em) e se o tempo aparece. `{matéria}`, `{hoje}` e `{rodada}` viram o que são.

O nome também é da pessoa ("Jogando Roblox"): vai no campo `name` da atividade, que o Discord põe no lugar do nome do
aplicativo. E o tempo pode contar a partir de tantos dias atrás; como um tempo longo é escrito, quem decide é o Discord.

O Discord mostra a atividade em nome de um aplicativo registrado no site dele. O número desse aplicativo é público e
fica em `kDiscordApp` (`Study.cpp`); enquanto estiver vazio, a página pede o da própria pessoa.

## Fora

Forest e YPT não têm conexão oficial para outros programas. Um cliente não oficial pediria o e-mail e a senha da
conta, pode parar sem aviso e ir contra as regras deles: não usamos.
