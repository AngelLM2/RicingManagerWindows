# ADR-0029 — Windows 10

- **Data:** 2026-12-31
- **Estado:** proposta (branch `windows-10`; falta o teste num PC com Windows 10)
- **Contexto:** o Windows 10 era "melhor esforço" (D3), sem nenhum teste. O dono pediu suporte. O GitHub não tem Windows 10; o Windows Server 2022 (compilação 20348) usa o mesmo Explorer, a mesma barra e o mesmo menu Iniciar, e serve de medida.

## Decisões

1. **Mínimo: Windows 10 2004 (19041), 64 bits**, como o instalador já pedia. Nenhum programa importa função mais nova que isso (conferido nas tabelas de importação).
2. **`platform::isWindows11()`** (compilação 22000 ou mais nova) decide só o que o Windows 10 não desenha. `RMW_TEST_WINDOWS_10=1` faz os testes andarem pelo caminho do 10 em qualquer Windows.
3. **O que só o 11 desenha não some do rice.** Cantos, borda, cores do título e Mica dos outros apps, e o alinhamento da barra do Windows, continuam no arquivo e na janela, que diz "Só no Windows 11". Um rice feito no 10 funciona inteiro no 11.
4. **Barra redonda sem desfoque:** o 10 não arredonda janela nenhuma, então toda barra com cantos é desenhada por nós, sem o acrílico quadrado atrás.
5. **Ícones do Iniciar são nossos** (`apps/bar/ui/icons`). A fonte "Segoe Fluent Icons" é só do 11; o `glyph` de um rice usa a "Segoe MDL2 Assets" no 10.
6. **`mode = "mixed"`:** apps claros com barra escura, como o Windows 10 vem de fábrica. Antes, "Meu visual" salvava isso como escuro, e alternar claro/escuro não mudava nada, porque olhava a barra. Agora olha os apps.
7. **Áreas de trabalho:** o 10 guarda a atual na chave da sessão (`SessionInfo\<n>\VirtualDesktops`); a barra e o *tiler* leem e acompanham as duas.

## Consequências

- Versões anteriores à 2.1 não conhecem `mode = "mixed"` e avisam ao abrir um rice com ele.
- Borda colorida na janela em foco (janelas lado a lado) fica só no 11: no 10 seria preciso desenhar outra janela por cima.
