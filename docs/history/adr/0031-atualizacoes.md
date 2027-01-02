# ADR-0031 — Atualizações que chegam sozinhas

- **Data:** 2026-12-31
- **Estado:** aceita (falta conferir no Windows: a suíte `tests/system/sandbox/update-tests.ps1`)
- **Contexto:** o dono pediu que as versões novas cheguem às pessoas sem elas irem ao GitHub, sem servidor nosso e com algo gratuito do GitHub.

## Decisões

1. **Sem API e sem servidor.** Cada release já publica o instalador e o `SHA256SUMS.txt`. O app lê `releases/latest/download/SHA256SUMS.txt`: o nome do arquivo diz a versão e a linha diz o hash. Uma versão retirada do GitHub deixa de ser oferecida, e a que já tinha sido baixada é descartada na próxima procura.
2. **Quem fala com a internet é um processo à parte** (`rmw-core --update-worker`), num Job com limite de memória e sem filhos, como o que abre pacotes. O core só lê o relatório dele, e desligar o app no meio de um download encerra esse processo na hora. Ele não usa a regra "só DLLs da Microsoft" do core, porque antivírus e VPNs põem DLLs deles na rede.
3. **Quando:** alguns minutos depois de abrir e depois a cada quatro horas (até a 3.2, uma vez por dia), com um sorteio para os PCs não pedirem juntos. Sem rede, espera cada vez mais, até um dia. Em conexão paga por uso, só se a pessoa apertar o botão.
   **E avisa na tela** (pedido do dono, 3.3): um cartão no canto, do `rmw-bar` (`Notice`), com "Atualizar agora", "Depois" e "O que muda", em qualquer modo que não seja `off`. Não toma o foco, espera haver alguém no PC e nenhum jogo ou vídeo em tela cheia, sai sozinho se ninguém mexer nele e volta no dia seguinte (`worthTelling`). Sem visual nenhum aplicado, o `rmw-bar` abre só para dizer isso.
4. **`settings.toml` `[updates] mode`:** `auto` (padrão), `ask` ou `off`. Um `settings.toml` com erro conta como `off` até ser corrigido, porque pode ser o que ele dizia.
5. **Instala num momento calmo:** dez minutos sem ninguém usar, sem tela cheia, sem bateria baixa, sem troca de visual e sem a janela de configurações aberta; ou logo que a sessão começa, se já havia um instalador conferido esperando. Um PC que acabou de acordar não conta como parado.
6. **O instalador roda em silêncio com `/RELAUNCH=1`.** Ele para o core com `rmw shutdown --wait` (a barra, o vídeo e o tiler devolvem o que seguram), troca os programas e abre o core de novo, que religa o que o visual pede. Se falhar depois de parar o core, abre o core do mesmo jeito (`DeinitializeSetup`): ninguém fica sem o app.
7. **Nunca em laço.** Antes de abrir o instalador, o `state.json` guarda que ele foi tentado; se não der para gravar, não instala. O core seguinte vê se é a versão nova ou se falhou. Depois da primeira falha espera seis horas; depois da segunda, essa versão só vai pela mão da pessoa.
8. **Só a cópia instalada se atualiza,** com a pasta de dados padrão. Uma cópia de compilação ou com `--data-dir` próprio não.

## Em que se confia

- **HTTPS** (o certificado conferido pelo Windows), **o GitHub** e quem pode publicar neste repositório.
- **O SHA-256** do `SHA256SUMS.txt`: conferido ao baixar e de novo ao abrir, com o arquivo travado contra escrita entre a conferência e a abertura.
- Redirecionamentos só em HTTPS, na porta normal, para `github.com` e `*.githubusercontent.com`. O endereço conferido é o mesmo que é usado (uma leitura só).
- Só se instala uma versão maior que a atual.
- O pedido leva só o nome do app: nada da pessoa, do PC, nem a versão em uso. O GitHub vê o endereço IP, como em qualquer visita.

## O que ainda não está coberto

- **Sem assinatura de código.** O hash vem do mesmo lugar que o instalador: ele pega um download estragado ou trocado no caminho, não uma release publicada por quem tomou a conta. Quem publica uma release aqui chega aos PCs em `auto`; a conta do GitHub precisa de verificação em duas etapas. Quando houver certificado, o app deve exigir a assinatura também.
- Um programa que já roda como a pessoa pode mexer na pasta de dados e nos programas dela: a atualização não piora nem melhora isso.
- Não há volta automática para a versão anterior. Uma versão que não abre cai no modo seguro depois de três tentativas, e no modo seguro só o botão procura e instala.
- Quem desliga o ícone da bandeja e não tem nada ligado quase não tem o core aberto: para essa pessoa vale o botão.
- `RMW_UPDATE_SOURCE` troca a origem só por `http://127.0.0.1:<porta>/`, para os testes; o hash continua sendo conferido.
