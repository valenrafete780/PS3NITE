# PS3NITE para PS3 (PSL1GHT)

Port del juego `PS3NITE_frenni.html` (Three.js) a C + RSX. Titulo en el XMB: **PS3NITE**, icono: `ICON0.PNG` (el logo del juego sobre el azul del menu), fondo `PIC1.PNG`.

## Compilar
```
export PSL1GHT=/ruta/a/tu/psl1ght   # o ps3dev
make assets      # convierte game/PS3NITE_frenni.html -> pkg/USRDIR (python3, Pillow, numpy, ffmpeg)
make pkg         # -> PS3NITE.pkg
```
Instala el .pkg (Package Manager / debug pkg). Los datos quedan en `/dev_hdd0/game/PS3NITE01/USRDIR/` (el juego guarda ahi `save.bin`).

## Controles
| Mando | Accion |
|---|---|
| Stick izq. / L3 | mover / correr |
| Stick der. | apuntar |
| R2 o R1 | disparar |
| X | saltar (y elegir en menus) |
| Cuadrado | recargar |
| Circulo | abrir cofre / recoger (y volver en menus) |
| D-pad izq. / arriba / derecha | escopeta / Slurp / Chug Jug |
| D-pad abajo | bailar / parar |
| L1 (mantener) | rueda de emotes: stick der. y soltar |
| START | pausa |

## Estado
- La logica (bots, tormenta, cofres, tienda, skins, emotes, token pirata, guardado) se probo en un PC con graficos simulados (`test/`), sin errores con ASan/UBSan.
- **Lo que depende del SDK de PS3 (`gfx.c`, `audio_ps3.c`, `main.c`, Makefile) NO se pudo compilar ni probar aqui.** Los nombres de API estan escritos de memoria segun los samples de PSL1GHT; si el compilador se queja de algun nombre, compara con `samples/graphics/rsxtest`.
- Si la imagen sale vacia/negra, revisa primero `gfx_set_model` (orden de filas de las matrices).
