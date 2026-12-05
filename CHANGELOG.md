# Changelog

## 1.0.0 — 2026-12-05

Primeira versão pública do Matrixdesk, uma modificação independente e não oficial do AnyDesk 9.8.5 para Windows x86.

### O que esta versão faz

- Aplica tema escuro e visual verde inspirado em Matrix.
- Adiciona fundo Matrix e seleção de wallpaper PNG, JPEG ou BMP no painel inicial.
- Inclui um novo ícone Matrixdesk, gerado a partir do símbolo de conexão e incorporado em sete resoluções.
- Remove os banners de licença e o grupo Notícias da interface local.
- Remove os cartões de dicas e introdução do painel inicial, usando o caminho nativo que não os adiciona ao layout.
- Ajusta o tratamento local do limite de sessão e da contagem regressiva.
- Inclui ferramentas de build reproduzível, validação de patches e guia de contribuição.

### Como usar

Baixe `Matrixdesk-v1.0.0-windows-x86.zip`, extraia e execute `Matrixdesk.exe`. Mantenha `MatrixUi.dll` na mesma pasta. O botão **Wallpaper...** escolhe uma imagem; o menu da janela permite restaurar o fundo Matrix.

Os arquivos também são oferecidos separadamente. `SHA256SUMS.txt` contém os hashes dos downloads. O projeto Matrixdesk está na versão 1.0.0; a base AnyDesk e sua opção `--version` continuam identificadas como 9.8.5.

### Validação e limites

O build verifica o executável de entrada, os bytes de cada patch, o ciclo BCJ/LZMA, os imports da extensão e os recursos de ícone e versão. A inicialização por linha de comando é testada, e o painel e o botão de wallpaper foram observados na interface nativa.

A seleção manual de arquivo e a duração de uma sessão remota acima de cinco minutos ainda exigem confirmação de ponta a ponta. O executável modificado não mantém a assinatura original do fornecedor.

O Matrixdesk não é afiliado nem endossado pela AnyDesk. Os componentes proprietários continuam pertencendo aos seus respectivos titulares.
