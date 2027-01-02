# ADR-0033 — As telas prontas na compilação, e uma barra só

Data: 2027-01-01. Substitui a parte do ADR-0028 que montava tudo enquanto o programa roda.

## O problema

O dono: "focar bastante em otimizar a memória". Medido nos dois Windows, quase tudo estava no `rmw-bar`, e quase tudo
dele era o interpretador do Slint: cada tela (os widgets da mesa, a ilha, cada menu) era compilada ao abrir, e o que ele
compila **nunca é devolvido**, nem com a tela fechada. Cada troca de look compilava outra barra e deixava a anterior.

## Decisões

1. **As telas que são iguais para todos viram código na compilação** (`cmake/RmwScreens.cmake`, `slint_target_sources`).
   A mesma fonte `.slint`, o mesmo desenho; a tela passa de um bloco grande para quase nada, e abre sem esperar.
2. **Fala-se com elas pelo nome**, como antes (`BuiltUi::set_property("title", ...)`). As tabelas que ligam o nome à
   função são escritas pelo CMake a partir do próprio `.slint`; um nome que não existe vai para o log.
3. **Uma barra só** (`bar.slint`, `bar-column.slint`), que recebe as peças como linhas. Outro look, ou uma peça em outro
   lugar, não compila nada.
4. **O interpretador fica para a barra que tem peça de plugin**, cujo desenho só se conhece em execução. Dela só se
   compila o que é usado (`bar::onlyUsed`), e a mesma barra de novo é a que já havia.
5. As duas barras são iguais: `BuiltUiTests` compara pixels, medidas e cliques das duas.

## Consequências

- Uma janela nova na barra: o `.slint` com a janela no fim, o nome na lista de `rmw_build_screens`, `makeUi("nome")`.
- Uma lista que muda depois entra com `set_rows`; dentro de um valor, ela é copiada como está.
- O log diz, em `memory:`, quanto o processo guarda para si depois de cada passo.
