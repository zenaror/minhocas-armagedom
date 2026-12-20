# Validação de performance no Vita

O agregador usa o recorte de gameplay natural: início após a última janela abaixo de 5 FPS nas primeiras 40, fim na primeira janela de índice >100 abaixo de 15 FPS seguida por sete janelas com mediana entre 27 e 31 FPS. Confirme o encerramento no menu pela captura visual. Exclui capturas sem fim identificável, relógio diferente de 333 MHz, P8 fora da fila ou erros. O percentual é ponderado pela duração, não pela média das partidas.

- `python3 tools/vita-validation/agg.py build/validation/0500-baseline-0271/ALDEF-default` agrega os arquivos com esse prefixo.
- `python3 tools/vita-validation/agg2.py PREFIX_A PREFIX_B` compara grupos independentes.
- `python3 tools/vita-validation/natural-summary.py RUN/perf-video.log ...` recebe arquivos diretamente.
- `python3 tools/vita-validation/final-cadence-summary.py RUN ...` detalha o perfil com log assíncrono, os picos e a cadência do áudio.
- `audio-ab.sh OUTPUT [comando de validação ...]`, `cam-ab.sh OUTPUT [comando ...]` e `smoke.sh OUTPUT [comando ...]` capturam cada braço separado. Para A/B execute cada braço com o mesmo setup. A duração pode ser alterada por VITA_CAPTURE_SECONDS, a fonte Pulse por VITA_AUDIO_SOURCE e a câmera por VITA_CAMERA. Use o volume alto no adaptador de áudio do Vita. As gravações ficam fora do Git.

O harness histórico em `build/validation/0500-baseline-0271/` é local e usa swap de EBOOT, bridge do PluginDevVita e registry seed em `0501-replay-m4/`. Requer revisão do hash da instalação atual antes de reutilizar. O seu `ab-light.sh` atual executa o produto padrão, mesmo quando o nome do braço indica 0 ou 1. Para A/B de paleta confirme os valores efetivos de ASYNC_FLAG com run-product.sh e seus recibos, antes de interpretar os resultados. O harness depende de preparação e restauração externas. Os scripts de captura não trocam o EBOOT ou o registry por conta própria.

No produto: 720×408, render-p8=2 (fila=1), 333 MHz, Quick Play contra a IA; observe screenshots durante a partida e confirme o menu de encerramento. Restaure registry e opções após cada lote. As imagens/áudio/telemetria e os hashes dos VPKs ficam nos recibos de validação.
