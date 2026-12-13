# Arte da LiveArea

Os [modelos SVG](modelos/) têm as dimensões de cada área. Importe a sua arte na camada **Sua arte**, oculte **Guias** e exporte PNG de 8 bits, sem entrelaçamento. O empacotador conserva PNGs indexados e converte PNGs RGB para uma paleta de até 256 cores com Pillow e libimagequant.

| Caminho dentro da pasta de arte | Dimensões | Uso |
| --- | --- | --- |
| `icon0.png` | 128 × 128 | Ícone da bolha |
| `livearea/contents/bg0.png` | 840 × 500 | Fundo da LiveArea |
| `livearea/contents/startup.png` | 280 × 158 | Cartão do botão Iniciar |
| `pic0.png` | 960 × 544 | Imagem de abertura do sistema |

O empacotador usa os quatro PNGs locais e o layout do repositório. Passe um VPK já identificado como **Worms Armageddon**, TITLE_ID `WAVT00005`, e escolha uma versão nova para distinguir a atualização.

```sh
python3 vita/livearea/package.py Base.vpk /caminho/para/arte Worms-Armageddon-LiveArea.vpk --version 00.78
```

O pacote atualiza a mesma bolha e conserva o executável. Guarde localmente a arte comercial e os VPKs. O modelo de carregamento interno é uma referência de composição para uma futura tela desenhada pelo jogo.
