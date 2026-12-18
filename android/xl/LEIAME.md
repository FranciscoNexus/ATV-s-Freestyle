# Análise para o tradutor do aparelho

Só endereços (nenhum byte do jogo): inícios de função e tabelas de salto do
Pure.exe e das DLLs, como o angr achou. O tradutor (recomp/a64) usa como
raízes extras; o resto ele descobre lendo a cópia do usuário.

Formato: `f <endereço>` e `j <endereço do salto> <n> <alvos...>` (hexadecimal).
