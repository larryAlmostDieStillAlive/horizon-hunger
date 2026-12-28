# Guía de configuración (español)

El mod funciona apenas lo instalas: la barra aparece y se vacía con el tiempo.
Para que el hambre **mate**, aplique **debuffs** y el crafteo **gaste carne**,
el mod necesita saber dónde guarda el juego la vida de Aloy y la cantidad de
carne. Esas direcciones se buscan una sola vez con Cheat Engine.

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
- **F7, mantener presionada:** craftea la receta elegida. El anillo alrededor
  del ícono se completa; si sueltas antes, se cancela y no gastas carne.
- La comida llena la barra **de a poco**, como la curación. La parte más clara
  de los bloques indica cuánto falta por llenarse.
- Cocinar o craftear con carne dentro del propio juego también te alimenta.
- Por debajo de 50, 25 y 10 de hambre empiezas a perder vida máxima. Al
  morirte de hambre, la pantalla se tiñe de rojo antes. Con la barra en 0,
  Aloy muere.
- Cada partida guardada recuerda su hambre. Al cargarla, vuelves al valor que
  tenías cuando guardaste.

## Problemas frecuentes

| Problema | Solución |
|---|---|
| No veo la barra | Usa el modo Sin bordes o Ventana. Revisa que exista `HungerMod.log` junto al juego. |
| `Health: (unreadable)` | El puntero no sirve en esta sesión: haz el pointer scan otra vez y elige otro resultado. |
| "MEAT NOT CONFIGURED" | Falta `[Meat1] Count` en el ini. |
| El hambre no se restaura al cargar | Revisa el log: deben aparecer líneas `Game loaded ...` y `Game saved ...`. Envía ese log si no aparecen. |
| El juego no abre después de instalar | Ejecuta `uninstall.bat` y comprueba que `winmm_orig.dll` sea de 64 bits (el instalador lo verifica). |
