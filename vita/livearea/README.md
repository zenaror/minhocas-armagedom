# Arte da LiveArea

O build padrão do port inclui ícone, fundo, cartão e imagem de abertura vindos de [art/](art/). O VitaSDK incorpora os arquivos no mesmo VPK de `Worms Armageddon` (`WAVT00005`). O perfil `STUB` gera a bolha de diagnóstico. Configure `-DWA_VITA_APP_VERSION=NN.NN` para definir o número interno da build, exibido automaticamente no rodapé do fundo da LiveArea e no `APP_VER` do VPK. Esse número é independente da versão pública da release. A arte original é mantida no repositório. O texto é gerado com Pillow (10.1 ou superior).

## Personalização

Os [modelos SVG](modelos/) têm as dimensões de cada área. Importe a sua arte na camada **Sua arte**, oculte **Guias** e exporte PNG de 8 bits, sem entrelaçamento. O empacotador conserva PNGs indexados e converte PNGs RGB para uma paleta de até 256 cores com Pillow e libimagequant.

| Caminho dentro da pasta de arte | Dimensões | Uso |
| --- | --- | --- |
| `icon0.png` | 128 × 128 | Ícone da bolha |
| `livearea/contents/bg0.png` | 840 × 500 | Fundo da LiveArea |
| `livearea/contents/startup.png` | 280 × 158 | Cartão do botão Iniciar |
| `pic0.png` | 960 × 544 | Imagem de abertura do sistema |

Para uma arte alternativa em um VPK já gerado, o empacotador usa os quatro PNGs locais e o layout do repositório. Passe um VPK já identificado como **Worms Armageddon**, TITLE_ID `WAVT00005`, e escolha uma versão nova para distinguir a atualização.

```sh
python3 vita/livearea/package.py Base.vpk /caminho/para/arte Worms-Armageddon-LiveArea.vpk --version 00.78
```

O pacote atualiza a mesma bolha e conserva o executável. Guarde localmente os VPKs e qualquer arte alternativa que você não tenha autorização para compartilhar. O modelo de carregamento interno é uma referência de composição para uma futura tela desenhada pelo jogo.
