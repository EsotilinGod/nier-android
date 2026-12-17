# Pruebas de rendimiento en Android

En esta rama abre el menú principal y pulsa Jugar para guardar la configuración actualizada. Elige 720p, gráficos bajos y el controlador del sistema. La rama solicita una escala de 1,0. El juego puede imponer otro límite interno. Comprueba el tamaño del pase 3D principal en una captura de GPU antes de afirmar que se mantienen 1280 × 720. El tamaño de la pantalla y el del HUD no bastan.

## Comparación en el teléfono

1. Activa Medir tiempo de GPU. Mantén iguales las sombras, el límite de FPS y la temperatura inicial. Compara con una compilación de referencia con la misma escala interna.
2. Repite el mismo recorrido con partículas durante un minuto y vuelve a abrir el juego para la segunda pasada. Conserva la caché y las partidas.
3. Exporta los registros inmediatamente después. Busca GPU, replay, fence wait y pipelines en NVN / GPU. Android puede haber descartado mensajes antiguos. Descarta la primera ventana de FPS y compara las dos pasadas por separado.
4. Si tienes ADB, puedes guardar la salida durante la partida con `adb logcat -v threadtime nier:V '*:S' > nier-runtime.txt`. Detén la captura con Ctrl+C.

## Perfetto

Desde la raíz del repositorio, en una terminal compatible con redirección de entrada, inicia una captura de 20 segundos durante el recorrido.

```sh
adb shell perfetto --txt -c - -o /data/misc/perfetto-traces/nier.perfetto-trace < games/nier/tools/mali.pbtxt
adb pull /data/misc/perfetto-traces/nier.perfetto-trace
```

Abre el archivo en https://ui.perfetto.dev y busca NVN compile replay, NVN compile worker y NVN pipeline wait. Compara los intervalos con FrameTimeline. La espera puede incluir compilación en el propio hilo. No sumes intervalos superpuestos. Las trazas pueden incluir actividad de otras aplicaciones. Revísalas antes de compartirlas.

## Prueba de precarga sin Android

```sh
g++ -std=c++20 -Iruntime/src/nvn tests/nvn_warm_scan_test.cpp -o warm-test
./warm-test
```

El resultado cuenta registros examinados en un caso sintético con 257 entradas pendientes y 1000 envíos sin shaders nuevos. No mide FPS.
