# Horizon Hunger: guía de configuración (español)

## No hace falta configurar nada

Desde la versión 1.1 el mod encuentra solo la vida de Aloy y la carne del
inventario (modo `auto`, verificado con las versiones 1.0.37.0 y 1.5.80.0 del juego). No hace
falta Cheat Engine.

1. Instala el mod y pon el juego en modo **Sin bordes** (Borderless).
2. Abre `HungerMod.log`, junto al juego, y busca la línea
   `Game access: native (...)`. Si aparece, todo está listo.
3. En el juego, presiona **F9**: el panel muestra `Backend: native`, tu vida,
   la comida que tienes y el estado de la enfermedad.

Si tu versión del juego es otra, el mod igual intenta encontrar las funciones:
primero por los nombres con los que el juego las registra para sus scripts
(`Entity_ExportedGetHealth`, etc.) y después por patrones cortos que verifican
la forma de cada función. El log dice con qué método encontró cada una.

Solo si el log dice `this game version does not match`, el mod no pudo
encontrar ni la vida ni al jugador. En ese caso sigue el resto de esta guía
para buscar las direcciones a mano con Cheat Engine (modo de respaldo).

Al cargar una partida o volver de una pantalla de carga, el hambre espera
`[Hunger] StartDelaySeconds` segundos (15 por defecto) antes de empezar a bajar.

## Modo de respaldo con Cheat Engine

Sin estas direcciones la barra funciona igual, pero el hambre no **mata**, no
aplica **debuffs** y el crafteo no **gasta carne**.

## 1. Preparación

1. Instala [Cheat Engine](https://www.cheatengine.org/) (durante la instalación,
   rechaza el software adicional que te ofrece).
2. Inicia el juego en modo **Sin bordes** (Borderless) y carga una partida.
3. Presiona **F9**: aparece el panel de depuración debajo de la barra. Ahí vas a
   ver en vivo lo que lee el mod.

## 2. Encontrar la vida de Aloy

1. En Cheat Engine, haz clic en el ícono de la computadora y elige
   `HorizonForbiddenWest.exe`.
2. Configura **Value Type: Float** y **Scan Type: Unknown initial value**, y
   presiona **First Scan**.
3. Recibe daño en el juego (por ejemplo, saltando desde una altura). Vuelve a
   Cheat Engine, elige **Decreased value** y presiona **Next Scan**.
4. Cúrate, elige **Increased value** y presiona **Next Scan**. Si no cambió
   nada, usa **Unchanged value**.
5. Repite hasta que queden pocas direcciones. La correcta muestra tu vida
   actual: por ejemplo, 500 con la barra llena.
6. Haz doble clic en la dirección para pasarla a la lista de abajo.

## 3. Hacer que funcione después de reiniciar (pointer scan)

La dirección cambia cada vez que abres el juego, así que hace falta un
**puntero**.

1. En la lista de abajo, haz clic derecho sobre la dirección y elige
   **Pointer scan for this address**. Deja las opciones por defecto, presiona
   **OK** y guarda el resultado.
2. Cierra el juego, vuelve a abrirlo y carga la **misma** partida.
3. Busca la vida otra vez (pasos del punto 2) para obtener la dirección nueva.
4. En la ventana del pointer scan, elige **Pointer scanner → Rescan memory**,
   pega la dirección nueva y presiona **OK**.
5. Repite una o dos veces más. Elige un resultado corto, con pocos offsets.

## 4. Escribirlo en el ini

Cheat Engine muestra algo así: `"HorizonForbiddenWest.exe"+0812ABC0` con los
offsets `10`, `88` y `1C4`. Escríbelo así en `HungerMod.ini` (todos los números
van en hexadecimal, tal como los muestra Cheat Engine):

```ini
[Game]
Health = HorizonForbiddenWest.exe+0812ABC0 -> 10 -> 88 -> 1C4
HealthType = float
```

En el juego, presiona **F8** para recargar el ini y **F9** para verificar. La
línea `Health:` debe mostrar tu vida actual.

## 5. Encontrar la carne

Haz lo mismo con la carne:

1. **Value Type: 4 Bytes**, **Scan Type: Exact Value**, con la cantidad de carne
   que tienes.
2. Recoge o vende carne para cambiar la cantidad y busca el valor nuevo.
3. Haz el pointer scan igual que con la vida.
4. Escríbelo en el ini:

```ini
[Meat1]
Name = Meat
Count = HorizonForbiddenWest.exe+0812ABC0 -> 30 -> 18
Type = int32
```

Si hay varios tipos de carne, agrega `[Meat2]`, `[Meat3]`, etc. El crafteo
gasta primero la de `[Meat1]`.

## 6. Cómo se juega

- **F7, toque corto:** cambia de receta (Small Ration → Hearty Ration → Feast).
  Si Aloy está enferma, también pasa por las dosis de medicina
  (Light Dose → Strong Dose → Full Cure).
- **F7, mantener presionada:** craftea lo elegido. El anillo alrededor del
  ícono se completa; si sueltas antes, se cancela y no gastas nada.
- **Qué pide cada porción** depende del hambre (`[Food]`):
  - últimos 3 bloques (menos de 30): 1 Wild Meat;
  - de 30 a 60: 1 Wild Meat + 1 carne verde (ave, cordero, pescado, escorpión...);
  - de 60 a 90: 1 Wild Meat + 1 carne verde + 1 Rich Meat;
  - de 90 en adelante: solo 1 Fiberzest (la única comida violeta del juego).
  La Small Ration es 1 porción, la Hearty Ration 3 y la Feast 5. El HUD muestra
  el costo y cuántas puedes hacer.
- **Joystick:** en `[Crafting] Gamepad` pon una combinación de botones que se
  mantienen juntos, por ejemplo `LB+DPadDown` (o `L1+DPadDown` con nombres de
  PlayStation). El `.ini` trae la lista completa de botones para copiar. Funciona
  con mandos XInput (Xbox) y con mandos de PlayStation a través de Steam Input.
- Debajo de la barra se ve la ración elegida y los íconos de la tecla o los
  botones a usar (`[Hud] ShowControls = true`). Se ocultan junto con el resto
  del HUD.
- La duración del hambre se configura en segundos: `[Hunger] SecondsToEmpty`
  (24000 = 6 h 40 min, un cuadradito cada 40 minutos).
- La comida llena la barra **de a poco**, como la curación. La parte más clara
  de los bloques indica cuánto falta por llenarse.
- Cocinar o craftear con carne dentro del propio juego también te alimenta.
- Por debajo de 50, 25 y 10 de hambre empiezas a perder vida máxima. Al
  morirte de hambre, la pantalla se tiñe de rojo antes. Con la barra en 0,
  Aloy muere.
- En el último bloque la vida baja hasta 1 y se queda ahí; cuando el bloque se
  vacía, Aloy muere.
- Cada partida guardada recuerda su hambre y su enfermedad. Al cargarla,
  vuelves a los valores que tenías cuando guardaste.

## 7. Enfermedades

- Cada 5 minutos de juego (`[Sickness] RollEveryMinutes`) hay una chance de
  enfermarse. Con la barra de hambre llena es 5 % para las fáciles (tier 1),
  3 %, 2 % y 1 % para la más difícil (tier 4). Cada bloque de hambre que falta
  multiplica esa chance por 1.05 (`HungerCoefficient`).
- Hay 148 enfermedades. Cada una se cura con un objeto:
  tier 1 con Metal Shards, tier 2 con una pieza verde de máquina, tier 3 con una
  pieza azul y tier 4 con una pieza violeta (máquinas apex, fin del juego). La
  lista completa está en `docs/SICKNESS-TABLE.md`.
- Enferma, aparece una segunda barra que se **llena** (de 2 a 6 horas según el
  tier). Va de amarillo a violeta y a rojo, y quita vida máxima como el hambre;
  se aplica el peor de los dos efectos. Si se llena, Aloy muere y reaparece
  todavía enferma, con la barra en 50.
- Debajo de la barra el HUD dice qué objeto la cura y de dónde sale. Las dosis
  y cuánto curan se cambian en `[Medicine]`.

## Problemas frecuentes

| Problema | Solución |
|---|---|
| No veo la barra | Usa el modo Sin bordes o Ventana. Revisa que exista `HungerMod.log` junto al juego. |
| `Backend: native (no player loaded)` | Es normal en el menú principal y en las pantallas de carga; el hambre está en pausa. |
| `Health: (unreadable)` | Modo de respaldo: el puntero no sirve en esta sesión; haz el pointer scan otra vez y elige otro resultado. |
| "MEAT NOT CONFIGURED" | Modo de respaldo: falta `[Meat1] Count` en el ini. |
| "NOT ENOUGH FOOD" | Te faltan ingredientes para esa ración; el HUD muestra qué pide. |
| "NOT ENOUGH CURE ITEMS" | Te faltan piezas para esa dosis. |
| "MEDICINE NEEDS NATIVE GAME ACCESS" | El modo de respaldo con Cheat Engine solo conoce la carne. |
| El hambre no se restaura al cargar | Revisa el log: deben aparecer líneas `Game loaded ...` y `Game saved ...`. Envía ese log si no aparecen. |
| El juego no abre después de instalar | Ejecuta `uninstall.bat` y comprueba que `winmm_orig.dll` sea de 64 bits (el instalador lo verifica). |
