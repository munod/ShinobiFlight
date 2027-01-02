# Site do ShinobiFlight (GitHub Pages)

Blog em Jekyll com artigos bilíngues (pt-BR em `/`, inglês em `/en/`).

## Escrevendo um artigo

Crie um par de arquivos em `site/_posts/` com o mesmo `ref` e `lang` diferente:

- `2027-01-03-slug-pt.md` com `lang: pt`, `ref: meu-artigo`, `permalink: /pt/meu-artigo/`
- `2027-01-03-slug-en.md` com `lang: en`, `ref: meu-artigo`, `permalink: /en/meu-artigo/`

Front matter mínimo:

```yaml
---
title: "Título"
date: 2027-01-03 10:00:00 -0300
lang: pt
ref: meu-artigo
permalink: /pt/meu-artigo/
tags: [experimento, msp]
summary: "Resumo curto que aparece no índice e no meta description."
---
```

Arquivos grandes de log/CSV não devem ir para o repositório; use gráficos,
tabelas e trechos pequenos.

## Preview local

```bash
cd site
bundle install
bundle exec jekyll serve
```

O site fica em `http://localhost:4000/ShinobiFlight/`.

## Deploy

Cada push em `main` que altere `site/**` (ou o workflow) dispara
`.github/workflows/pages.yml`, que constrói com Jekyll e publica no GitHub Pages.
O repositório precisa ter **Settings → Pages → Source: GitHub Actions** habilitado
(uma vez só).

URL esperada: `https://munod.github.io/ShinobiFlight/`
