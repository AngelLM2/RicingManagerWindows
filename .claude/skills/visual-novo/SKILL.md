---
name: visual-novo
description: Regras para mexer no visual e na lógica do Ricing Manager com qualidade de entrega, inclusive fora do Windows. Use em toda mudança de tela, tema, logo, barra, rice ou correção de bug deste repositório.
---

# Visual novo: como trabalhar aqui

O alvo é o canvas "Ricing Manager: proposta visual". O plano e o estado de cada item ficam em
`docs/18-plano-v2-visual.md`. As regras de código de `CONTRIBUTING.md` continuam valendo.

## Regras do visual

1. **O app veste o rice.** Nenhuma tela escreve cor: tudo vem de `Theme` (`ui/theme.slint`), que o C++
   preenche com `themeOf()` (`apps/settings/model`). Cor fixa só na logo (preto e branco) e em amostras.
2. **Componentes de `ui/common.slint`**, não os de `std-widgets`: os do Slint seguem o Windows, não o rice.
3. **Só cor chapada, degradê, canto redondo e imagem.** Sem desfoque e sem sombra: o renderizador é a CPU
   e é isso que mantém a janela leve.
4. **Nada de texto que explica o óbvio.** Uma frase por ajuste, e só quando ela evita um erro.
5. **Nenhuma função some.** Antes de trocar uma página, liste o que ela lê e chama em `Api`; depois confira
   com `tools/preview/coverage.py`. Uma função pode mudar de lugar, nunca desaparecer.
6. **Contraste:** texto 4,5:1 no mínimo, controles 3:1. `themeOf()` garante, e o teste confere.
7. **Teclado e Narrador:** todo controle recebe foco, mostra o foco, aceita Espaço/Enter e tem nome.
8. **Texto novo** nasce em inglês dentro de `@tr()` e ganha a tradução em `apps/settings/lang/pt_BR.tsv` no mesmo
   commit; `scripts/translations.ps1` acusa o que faltou e escreve o `.po`.
9. **Logo:** bloco preto, dois olhos brancos olhando para a frente. O estado do app escolhe a expressão;
   parada, ela só pisca e olha em volta de vez em quando. Sem animação quando o Windows pede menos movimento.

## Regras da lógica

1. Um bug só conta como bug com o caminho escrito: entrada, estado, resultado errado, linha.
2. Correção vem com um teste que falha antes e passa depois. Se só o Windows pode provar, isso é dito no
   plano, na lista "Falta conferir no Windows".
3. O Windows da pessoa vem primeiro: nada muda sem ter como voltar (contrato `IModule`).
4. `libs/domain` não conhece o Windows. O que dá para ser função pura vai para lá ou para `model`, e é testado.

## Portões: nada é "pronto" sem passar

| Portão | Como | Prova |
|---|---|---|
| A. Compila | `slint-compiler` sem aviso; C++ para Windows | saída sem erro |
| B. Aparece certo | desenhar cada tela com o renderizador do app, em 1280x800, 820x520 e 200% | olhar a imagem, comparar com o canvas |
| C. Nada sumiu | `coverage.py` | toda função e valor de `Api` é usada |
| D. Lógica | testes de unidade | todos passam |
| E. Roda | abrir a janela de verdade | abre, troca de página, fecha |
| F. Outros olhos | revisão do diff por quem não escreveu | cada achado corrigido ou anotado |

Em cada relato: o que foi **visto funcionando**, o que foi **só compilado** e o que **só o Windows prova**.
Nunca juntar os três. Uma falha é contada como falha.

## Fora do Windows

- Ferramentas baixadas, builds e imagens de teste ficam fora do repositório, numa pasta só, com a
  conferência do SHA-256. No fim, essa pasta é apagada.
- Nada de `push`, release ou mudança no PC de alguém sem o dono pedir.
