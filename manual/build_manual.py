# WAREHOUSE PLANET: the user's manual, Spanish and English, from one source (both stay in step).
#   python3 build_manual.py        -> manual_es.html, manual_en.html (then Edge prints them: make_pdf.sh)
# Pictures: shots/ (the simulator, app/tests/manual.txt), app/ (the companion's --test), art/ (creature.h).
import html, os

HERE = os.path.dirname(os.path.abspath(__file__))
L = None                                     # the language being written


def t(es, en):
    return es if L == 'es' else en


def shot(f, cap_es, cap_en, cls='shot'):
    return f'<figure class="{cls}"><img src="{f}"><figcaption>{t(cap_es, cap_en)}</figcaption></figure>'


def table(head, rows):
    h = ''.join(f'<th>{c}</th>' for c in head)
    b = ''.join('<tr>' + ''.join(f'<td>{c}</td>' for c in r) + '</tr>' for r in rows)
    return f'<table><tr>{h}</tr>{b}</table>'


def kbd(s):
    return f'<span class="k">{s}</span>'


B = {n: kbd(n) for n in ['EDIT', 'HOME', 'GLO', 'SAVE', 'FX', 'ENV', 'ARP', 'SEQ', 'PLAY', 'REC', 'SEL', 'LFO',
                         'OCT-', 'OCT+', 'SELECT', 'ALGO', 'PRESET', 'K1', 'K2', 'K3', 'K4', 'MASTER']}


def sections():
    S = []

    def sec(es, en, body, cls=''):
        S.append((t(es, en), body, cls))

    # ------------------------------------------------------------------ what it is
    sec('Qué es Warehouse Planet', 'What Warehouse Planet is', f'''
<p>{t('Warehouse Planet es un firmware para el <b>M-VAVE FM-1</b> que lo convierte en un juguete para <b>inventar sonidos</b>. No trae presets: cada vez que lo enciendes, cada una de sus cuatro pistas recibe un circuito nuevo, hecho por la máquina al estilo de Pure Data. Tú tiras los dados, mutas, cruzas, doblas y editas esos circuitos hasta encontrar sonidos que nadie ha escuchado.',
'Warehouse Planet is firmware for the <b>M-VAVE FM-1</b> that turns it into a toy for <b>inventing sounds</b>. It has no presets: every time you switch it on, each of its four tracks gets a brand-new circuit, built by the machine in the manner of Pure Data. You roll the dice, mutate, breed, bend and edit those circuits until you find sounds nobody has heard.')}</p>
<p>{t('Cada sonido es una <b>criatura</b>: en vez de un nombre, la pantalla muestra un bichito de colores que baila y abre la boca con el sonido, y un <b>tag de graffiti</b> que es su firma. La misma criatura aparece en el FM-1 y en la app.',
'Every sound is a <b>creature</b>: instead of a name, the screen shows a small colourful being that dances and opens its mouth with the sound, and a <b>graffiti tag</b> that is its signature. The same creature shows on the FM-1 and in the app.')}</p>
<p>{t('Además puede tocar sola (patrones que viven), armar canciones generativas, mezclar dos canciones como un DJ, mandar pulsos a un sintetizador de video y hablar con una app compañera para Windows y Android.',
'It can also play by itself (living patterns), build generative songs, mix two songs like a DJ, send pulses to a video synth and talk to a companion app for Windows and Android.')}</p>
''')

    # ------------------------------------------------------------------ install
    sec('Instalación', 'Installing', f'''
<div class="two"><div><ol>
<li>{t('<b>Respalda primero la flash completa</b> del FM-1 con M-Flasher. Así siempre puedes volver al firmware original.', '<b>First back up the FM-1\'s whole flash</b> with M-Flasher, so you can always go back to the original firmware.')}</li>
<li>{t('Instálalo desde el navegador (Chrome o Edge, con el FM-1 conectado por USB): <code>booleanmuse.github.io/Warehouse-Planet/install</code>, o encuéntralo en Firmware Hub. También puedes flashear el archivo <code>warehouse-planet-X.Y.fwsc</code> de la release con M-Flasher.', 'Install it from the browser (Chrome or Edge, with the FM-1 connected by USB): <code>booleanmuse.github.io/Warehouse-Planet/install</code>, or find it on the Firmware Hub. You can also flash the release\'s <code>warehouse-planet-X.Y.fwsc</code> with M-Flasher.')}</li>
<li>{t('Al encender verás la intro (el logo, estrellas y un texto que corre). Toca cualquier tecla o gira cualquier perilla para empezar.', 'At power-on you see the intro (the logo, stars and a scrolling text). Touch any key or turn any knob to start.')}</li>
</ol></div>{shot('shots/m00-intro.png', 'La intro al encender.', 'The intro at power-on.', 'shot small')}</div>
<p class="note">{t('Los ajustes (tempo, estilo, mezcla…) se guardan solos a los 3 segundos. Los <b>sonidos no</b>: al apagar se pierden, salvo los que guardes en el BANCO (SAVE) o en una canción del banco de canciones.',
'Settings (tempo, style, mix…) save themselves after 3 seconds. <b>Sounds do not</b>: they are gone at power-off, except the ones you keep in the BANK (SAVE) or in a song of the song bank.')}</p>
''')

    # ------------------------------------------------------------------ panel
    sec('El panel', 'The panel', f'''
<p>{t('Casi todo funciona igual en todas las páginas: los botones abren páginas, las perillas grandes (SELECT, ALGO, PRESET) eligen y cambian, y las cuatro perillas K1–K4 ajustan lo que se ve en pantalla.',
'Almost everything works the same on every page: the buttons open pages, the big knobs (SELECT, ALGO, PRESET) pick and change, and the four knobs K1–K4 set what the screen shows.')}</p>
{table([t('Control', 'Control'), t('Qué hace', 'What it does')], [
 [B['EDIT'], t('Página CIRCUITO: el sonido de la pista como un patch de Pd. En otras páginas: confirmar / cargar.', 'CIRCUIT page: the track\'s sound as a Pd patch. On other pages: confirm / load.')],
 [B['HOME'], t('Página MIX: las cuatro pistas, su grupo (rol), nivel, paneo, vida y variación. Otra vez en MIX: SC en el grupo (sonidos, FX, ambos o nada).', 'MIX page: the four tracks, their group (role), level, pan, life and vary. Again on MIX: SC in the group (sounds, FX, both or none).')],
 [B['ENV'], t('Página PATCH: editar el circuito caja por caja. Otra vez: bloquear / soltar la caja.', 'PATCH page: edit the circuit box by box. Again: hold / free the box.')],
 [B['ARP'], t('Página EVOLVE: cuatro hijos del sonido. Otra vez: quedarse con el que suena y seguir criando.', 'EVOLVE page: four children of the sound. Again: keep the one heard and breed on.')],
 [B['FX'], t('Página SPACE: envíos a eco y nube, y el efecto propio de la pista. Otra vez en INSERT o MASTER FX: encender o apagar el circuito FX.', 'SPACE page: sends to echo and cloud, and the track\'s own effect. Again on INSERT or MASTER FX: the FX circuit on or off.')],
 [B['GLO'], t('Página GLOBAL: PAULA, MASTER, HARMONY, SYNC, STYLE y VIDEO.', 'GLOBAL page: PAULA, MASTER, HARMONY, SYNC, STYLE and VIDEO.')],
 [B['SAVE'], t('Página BANCO (32 sonidos). En el banco: guardar aquí.', 'BANK page (32 sounds). On the bank: keep it here.')],
 [B['SEQ'], t('Página SONG; otra vez: SONGS (banco de canciones); otra vez: DJ.', 'SONG page; again: SONGS (the song bank); again: DJ.')],
 [B['PLAY'], t('Las cuatro pistas tocan solas (sus patrones vivos). Otra vez: parar.', 'The four tracks play by themselves (their living patterns). Again: stop.')],
 [B['REC'], t('Detenido: RESAMPLE (el sonido se vuelve sample). Tocando: graba lo que tocas. En SONG: una toma. En DJ: el scratch.', 'Stopped: RESAMPLE (the sound becomes a sample). Playing: records what you play. On SONG: a take. On DJ: the scratch.') + t(' En LFO: siempre RESAMPLE.', ' On LFO: always RESAMPLE.')],
 [B['SEL'], t('Pasa a la siguiente pista (1→2→3→4).', 'Steps to the next track (1→2→3→4).')],
 [f"{B['OCT-']} {B['OCT+']}", t('Octava del teclado (−2 a +2).', 'Keyboard octave (−2 to +2).')],
 [B['SELECT'], t('Elige: la pista, la fila, la caja, el hijo, la ranura…', 'Picks: the track, the row, the box, the child, the slot…')],
 [B['PRESET'], t('Derecha: dados (un sonido nuevo). Izquierda: el sonido anterior.', 'Right: dice (a new sound). Left: the sound before.')],
 [B['ALGO'], t('Derecha: mutar (más rápido, más cambio). Izquierda: deshacer.', 'Right: mutate (faster, more change). Left: undo.')],
 [f"{B['K1']}–{B['K4']}", t('Los cuatro ajustes de la página (en CIRCUITO: cuatro “dobleces” ocultos del circuito).', 'The page\'s four settings (on CIRCUIT: four hidden “bends” of the circuit).')],
 [t('Teclas', 'Keys'), t('Tocan la pista elegida. La presión dobla el sonido.', 'Play the chosen track. Pressure bends the sound.')],
 [f"{B['HOME']} + {t('teclas blancas 1–4', 'white keys 1–4')}", t('Duerme / despierta la pista 1–4 (se calla y su mascota muestra una Z).', 'Puts track 1–4 to sleep / wakes it (it goes silent and its mascot shows a Z).')],
 [B['MASTER'], t('Volumen general.', 'Master volume.')],
 [B['LFO'], t('Página LFO: los dos LFOs del sonido, sus granos, RESAMPLE y MOVIMIENTO. Otra vez: el LFO elegido va al tempo o vuelve a ser libre.', 'LFO page: the sound\'s two LFOs, its grains, RESAMPLE and MOTION. Again: the chosen LFO goes on the tempo or back to free.')],
])}
''')

    # ------------------------------------------------------------------ screen
    sec('La pantalla', 'The screen', f'''
<div class="two">{shot('shots/m19-play.png', 'Tocando: el circuito vivo, la criatura arriba, la mascota abajo.', 'Playing: the live circuit, the creature on top, the mascot below.')}
<div><ul>
<li>{t('<b>Barra de título</b>: el número de pista, la <b>criatura</b> y el <b>tag</b> del sonido, la página, la batería y un punto rojo si graba. Los avisos breves (DICE, SAVED…) aparecen aquí un momento.', '<b>Title bar</b>: the track number, the sound\'s <b>creature</b> and <b>tag</b>, the page, the battery and a red dot while recording. Short messages (DICE, SAVED…) show here for a moment.')}</li>
<li>{t('<b>Centro</b>: la página.', '<b>Middle</b>: the page.')}</li>
<li>{t('<b>Las perillas son mascotas rave</b>: cada K1–K4 es una carita redonda de contorno grueso y un color plano, al estilo de los smileys y bichos de los flyers rave. Nacen del sonido, como su criatura: con cada sonido nuevo llegan cuatro nuevas, cada una con su estilo (rellena, aro de color o invertida), sus ojos (óvalos, puntos, tres ojos, guiño, estrellas, ojos grandes que miran, cejas enojadas), su boca (sonrisa, mueca que se abre, colmillos, una O) y lo que lleva (orejas de conejo, orejas redondas con estrella, orejas de diablo, aureola, antenas, orejas de mono, bigotes, una gota de ácido, mechones). Al girar la perilla cambia su humor: de dormida a sonrisa y a carcajada con la lengua afuera (en las perillas de centro, como PAN, frunce abajo del centro); el color pasa a un segundo color, las orejas y antenas se mecen y los ojos miran hacia donde apunta. Al girarla salta y entrecierra los ojos (&gt; &lt;); si no controla nada se pone gris y duerme. En CIRCUITO salen en chiquito junto a cada doblez.', '<b>The knobs are rave mascots</b>: each K1–K4 is a round face with a thick outline and one flat colour, in the manner of rave-flyer smileys and creatures. They are born from the sound, like its creature: every new sound brings four new ones, each with its look (filled, a colour ring or inverted), its eyes (ovals, dots, three eyes, a wink, stars, big eyes that look round, angry brows), its mouth (a smile, a grin that opens, fangs, an O) and what it wears (bunny ears, round ears with a star, devil ears, a halo, antennae, side ears, whiskers, an acid drip, tufts). Turning the knob turns its mood: from asleep to a smile to a wide grin with the tongue out (on centred knobs such as PAN it frowns below the middle); the colour moves to a second one, ears and antennae sway and the eyes look where it points. Turned, it jumps and squints (&gt; &lt;); with nothing to control it goes grey and sleeps. On CIRCUIT they show small beside each bend.')}</li>
<li>{t('<b>Escenario</b>: la mascota grande de la pista (cambia de color con el sonido), el osciloscopio con estrellas, la octava y los pasos del patrón.', '<b>Stage</b>: the track\'s big mascot (its colour moves with the sound), the scope with stars, the octave and the pattern\'s steps.')}</li>
<li>{t('<b>CPU / PK / X / V</b>: carga del procesador, su pico, cortes de audio y voces activas / permitidas. Si la carga sube mucho, el FM-1 baja voces solo y las devuelve cuando se calma.', '<b>CPU / PK / X / V</b>: processor load, its peak, audio dropouts and voices active / allowed. If the load climbs too high the FM-1 lowers the voices itself and gives them back when it calms down.')}</li>
<li>{t('<b>Abajo</b>: las cuatro mascotas (BASS, BIMBAM, DILLY, DJZAZ) como medidores de cada pista.', '<b>Bottom</b>: the four mascots (BASS, BIMBAM, DILLY, DJZAZ) as each track\'s meter.')}</li>
</ul></div></div>
''')

    # ------------------------------------------------------------------ creatures
    sec('Criaturas y tags', 'Creatures and tags', f'''
<p>{t('Los sonidos no tienen nombre a la vista: cada uno es una criatura generada al azar (un tótem, una máscara o una bolita, en colores planos y brillantes) y un tag de graffiti que no se lee, pero que siempre es el mismo para ese sonido. Así reconoces tus sonidos por su cara.',
'Sounds show no name: each one is a randomly made creature (a totem, a mask or a blob, in flat bright colours) and a graffiti tag that cannot be read but is always the same for that sound. You know your sounds by their face.')}</p>
<ul>
<li>{t('La criatura <b>baila</b> (rebota, mueve brazos y pies, parpadea) y <b>abre la boca</b> cuando su pista suena fuerte.', 'The creature <b>dances</b> (bobs, moves arms and feet, blinks) and <b>opens its mouth</b> when its track is loud.')}</li>
<li>{t('Sale en la barra de título, en MIX, en el BANCO (el tag), en EVOLVE (cada hijo es otra criatura) y en la app.', 'It shows in the title bar, on MIX, on the BANK (the tag), on EVOLVE (each child is another creature) and in the app.')}</li>
<li>{t('Al mutar o criar, el sonido cambia de nombre por dentro, así que también cambia de criatura.', 'When you mutate or breed, the sound changes its inner name, so it changes creature too.')}</li>
</ul>
<div class="art"><img src="art/row2.png"></div>
''')

    # ------------------------------------------------------------------ roles
    sec('Las pistas y sus grupos', 'Tracks and their groups', f'''
<p>{t('Hay cuatro pistas. Cada una pertenece a un <b>grupo</b> (rol) que guía a los dados. En MIX ({0}) gira {1} para cambiar el grupo de la pista elegida: al cambiarlo, tira los dados en ese grupo.'.format(B['HOME'], B['ALGO']),
'There are four tracks. Each belongs to a <b>group</b> (role) that guides the dice. On MIX ({0}) turn {1} to change the chosen track\'s group: changing it rolls the dice in that group.'.format(B['HOME'], B['ALGO']))}</p>
{table([t('Grupo', 'Group'), t('Para qué', 'What for')], [
 ['BEAT', t('Golpes: bombos, cajas, hats, percusión rara.', 'Hits: kicks, snares, hats, strange percussion.')],
 ['GLITCH', t('Ruidos, cortes, texturas que tartamudean.', 'Noises, cuts, stuttering textures.')],
 ['LEAD', t('Melodías y voces que se tocan con las teclas.', 'Melodies and voices to play on the keys.')],
 ['DRONE', t('Fondos largos, acordes, ambientes.', 'Long beds, chords, ambiences.')],
 ['ACID', t('Línea de bajo con filtro resonante, acentos y slides.', 'Bass line with a resonant filter, accents and slides.')],
 ['RAVE', t('Hoovers, reeses y stabs de los 90.', '90s hoovers, reeses and stabs.')],
 ['KEYS', t('Pianos y órganos: acordes felices, riffs.', 'Pianos and organs: happy chords, riffs.')],
 ['VOX', t('Voces cortadas, palabras gritadas, formantes.', 'Chopped voices, shouted words, formants.')],
 ['BREAKS', t('Breaks de batería cortados en 16 y reordenados.', 'Drum breaks cut in sixteen and rearranged.')],
 ['<b>EXPERIMENTAL</b>', t('Circuitos Pd extraños en los que <b>cada tecla toca su propia variante</b> (página siguiente).', 'Strange Pd circuits where <b>every key plays its own variant</b> (next page).')],
 ['<b>MELODY</b>', t('Un sonido cantable (pluck, campana, piano, lead suave) <b>y una melodía que suena bien</b> en la tonalidad de HARMONY. Cada tirada elige una de cuatro: un <b>gancho</b> corto que se repite y cambia al final, una <b>frase</b> de dos compases que pregunta y responde y vuelve a la tónica, un <b>arpegio</b> del acorde que sigue los cambios de acorde, o una <b>cadena de Markov</b> que escucha una frase corta (qué nota sigue a cuál) y luego improvisa caminando esas probabilidades.',
  'A singable sound (pluck, bell, piano, soft lead) <b>and a melody that sounds right</b> in HARMONY\'s key. Each roll picks one of four: a short <b>hook</b> said again and changed at the end, a two-bar <b>phrase</b> that asks, answers and comes home to the root, an <b>arpeggio</b> of the chord that follows the chord changes, or a <b>Markov chain</b> that hears a short phrase (which note follows which) and then improvises by walking those odds.')],
 ['<b>NATURE</b>', t('Animales y naturaleza, cada uno con su propio circuito: <b>pájaro</b> (trinos), <b>grillo</b>, <b>rana</b>, <b>lluvia</b>, <b>río</b>, <b>burbujas</b>, <b>viento</b>, <b>trueno</b>, <b>ballena</b> y <b>aullido</b>. Viven a su manera: llamadas y silencios, cantos seguidos, fondos que duran compases, un trueno de vez en cuando.',
  'Animals and nature, each its own circuit: <b>bird</b> (trills), <b>cricket</b>, <b>frog</b>, <b>rain</b>, <b>river</b>, <b>bubbles</b>, <b>wind</b>, <b>thunder</b>, <b>whale</b> and <b>howl</b>. They live their own way: calls and waits, chirping on, beds that last bars, a thunder now and then.')],
 ['<b>GRANULAR</b>', t('Una nube de granos <b>del sonido de una pista vecina</b> (la de antes o la de después). Al tirar, suena primero con granos del kit; un momento después (cuando dejas de girar) graba a la vecina en su propia ranura de usuario y arma la nube con eso. La barra de título dice de quién los tomó.',
  'A cloud of grains <b>of a neighbour track\'s sound</b> (the one before or after). A roll first plays the kit\'s grains; a moment later (once you stop turning) it records the neighbour into its own user slot and builds the cloud from it. The title bar says whose they are.')],
 ['<b>MUTABLE</b>', t('<b>Escucha a sus vecinas</b>: cuando suenan fuerte, abren o cierran su filtro y lo agachan o mueven su efecto (la fuente NEAR de la matriz). Y cada 8 compases tocando <b>se cruza con una de ellas</b>: toma parte de su circuito, su cadena o sus valores, y parte de su ritmo. {0} atrás deshace un cruce.'.format(B['ALGO']),
  '<b>It listens to its neighbours</b>: when they are loud they open or close its filter and duck it or move its FX (the matrix\'s NEAR source). And every 8 bars of PLAY <b>it breeds with one of them</b>: it takes part of its circuit, its chain or its values, and part of its rhythm. {0} back undoes a breeding.'.format(B['ALGO']))],
 ['<b>DUNGEON</b>', t('Dungeon synth: coros oscuros, cuerdas, arpas, flautas de 8 bits y campanas, con quintas abiertas; o un pad de un acorde por compás, o una melodía lenta.', 'Dungeon synth: dark choirs, strings, harps, 8-bit flutes and bells, with open fifths; either a pad, a chord a bar, or a slow tune.')],
 ['<b>80S</b>', t('Synthpop e italo (campanas FM, polysynths, bajo de octavas en semicorcheas, arpegios) y electro (bombos 808 que caen, robots, stabs sincopados).', 'Synthpop and italo (FM bells, polysynths, sixteenth octave bass, arpeggios) and electro (falling 808 booms, robots, syncopated stabs).')],
 ['<b>90S</b>', t('Eurodance y trance (saws, stabs de piano, bajo a contratiempo o rodando), jungle y trip-hop (breaks cortados, sub reese, notas lentas con espacio).', 'Eurodance and trance (saws, piano stabs, offbeat or rolling bass), jungle and trip-hop (chopped breaks, reese sub, slow notes with room).')],
 ['<b>STOCHASTIC</b>', t('Sonidos a la manera de SuperCollider (página “Ideas de SuperCollider”): ondas que se rehacen solas, caos, resonadores que suenan con polvo, y <b>un patrón</b> en vez de un ritmo fijo: duraciones, notas y silencios que se sortean de nuevo en cada vuelta, como un <code>Pbind</code>.',
  'Sounds in SuperCollider\'s manner (the “SuperCollider ideas” page): waves that redraw themselves, chaos, resonators rung by dust, and <b>a pattern</b> instead of a fixed rhythm: durations, notes and rests drawn anew each time round, like a <code>Pbind</code>.')],
 ['<b>INSTRUMENTS</b>', t('Instrumentos reales simulados, cada uno con su propio circuito: <b>guitarra</b>, <b>guitarra eléctrica</b>, <b>bajo</b>, <b>sax</b>, <b>flauta</b>, <b>clarinete</b>, <b>trompeta</b>, <b>violín</b>, <b>chelo</b>, <b>piano</b>, <b>marimba</b> (o vibráfono), <b>arpa</b> y <b>órgano</b>. El sonido lleva el nombre del instrumento y toca una melodía en la tonalidad de HARMONY, en su registro (el bajo abajo, la flauta arriba); los de soplo y arco sostienen las notas con vibrato.',
  'Real instruments, simulated, each its own circuit: <b>guitar</b>, <b>electric guitar</b>, <b>bass</b>, <b>sax</b>, <b>flute</b>, <b>clarinet</b>, <b>trumpet</b>, <b>violin</b>, <b>cello</b>, <b>piano</b>, <b>marimba</b> (or vibes), <b>harp</b> and <b>organ</b>. The sound is named after the instrument and plays a melody in HARMONY\'s key, in its own range (the bass low, the flute high); the blown and bowed ones hold their notes with vibrato.')],
])}
<p class="note">{t('GRANULAR graba en la memoria al tirar (el sonido puede cortarse un instante) y siempre reusa su misma ranura mientras sea suya; al encender no graba nada. MUTABLE solo se cruza mientras {0} corre.'.format(B['PLAY']), 'GRANULAR writes the memory when rolled (the sound may stop for a moment) and always reuses its own slot while it is its own; at power-on it writes nothing. MUTABLE only breeds while {0} runs.'.format(B['PLAY']))}</p>
{shot('shots/m20-melody-mix.png', 'MIX: la pista 1 en MELODY.', 'MIX: track 1 in MELODY.')}
{shot('shots/m03-mix.png', 'MIX: el grupo, la criatura y el nivel de cada pista.', 'MIX: each track\'s group, creature and level.')}
''')

    # ------------------------------------------------------------------ circuit
    sec('CIRCUITO: explorar un sonido', 'CIRCUIT: exploring a sound', f'''
<div class="two">{shot('shots/m01-circuit.png', 'El circuito como patch de Pure Data.', 'The circuit as a Pure Data patch.')}
<div><p>{t('Pulsa {0}. Ves el sonido de la pista como cajas y cables de Pure Data: arriba las entradas (<code>r note</code>, <code>r gate</code>…), abajo la salida <code>outlet~</code> y la cadena de efectos hasta <code>dac~</code>. Los cables brillan con la señal que pasa.'.format(B['EDIT']),
'Press {0}. You see the track\'s sound as Pure Data boxes and cables: the inputs on top (<code>r note</code>, <code>r gate</code>…), the <code>outlet~</code> output and the effects chain down to <code>dac~</code> at the bottom. Cables glow with the signal going through.'.format(B['EDIT']))}</p>
<ul>
<li>{B['PRESET']} → {t('<b>dados</b>: un circuito nuevo. ←: el de antes (hay historia).', '<b>dice</b>: a new circuit. ←: the one before (there is a history).')}</li>
<li>{B['ALGO']} → {t('<b>mutar</b>: pequeños cambios (gira rápido para más). ←: deshacer.', '<b>mutate</b>: small changes (turn fast for more). ←: undo.')}</li>
<li>{B['K1']}–{B['K4']}: {t('<b>doblar</b>: cada perilla mueve varios puntos escondidos del circuito; abajo del lienzo dice qué mueve sobre todo.', '<b>bend</b>: each knob moves several hidden points of the circuit; under the canvas it says what it mostly moves.')}</li>
<li>{t('Las teclas lo tocan; la presión lo dobla.', 'The keys play it; pressure bends it.')}</li>
</ul></div></div>
<p class="note">{t('Si algo te gusta, pulsa {0} y luego {0} otra vez para guardarlo en el banco.'.format(B['SAVE']), 'If you like something, press {0} and then {0} again to keep it in the bank.'.format(B['SAVE']))}</p>
''')

    # ------------------------------------------------------------------ experimental
    sec('EXPERIMENTAL: una variante por tecla', 'EXPERIMENTAL: a variant on every key', f'''
<div class="two">{shot('shots/m18-exper-mix.png', 'La pista 1 en el grupo EXPERIMENTAL.', 'Track 1 in the EXPERIMENTAL group.')}
<div><p>{t('En el grupo EXPERIMENTAL el circuito es solo el punto de partida. Cada <b>tecla</b> toca una <b>combinación al azar</b> de ese circuito:',
'In the EXPERIMENTAL group the circuit is only the starting point. Each <b>key</b> plays a <b>random combination</b> of that circuit:')}</p>
<ul>
<li>{t('otros valores en las entradas de las cajas,', 'other values on the boxes\' inlets,')}</li>
<li>{t('algunas cajas cambiadas por otro objeto de Pd con las mismas entradas (un <code>lop~</code> que se vuelve <code>hip~</code>, un <code>osc~</code> que se vuelve <code>phasor~</code>…),', 'some boxes swapped for another Pd object with the same inlets (a <code>lop~</code> that becomes a <code>hip~</code>, an <code>osc~</code> that becomes a <code>phasor~</code>…),')}</li>
<li>{t('a veces un cable que llega desde otra caja.', 'sometimes a cable coming from another box.')}</li>
</ul>
<p>{t('La <b>misma tecla</b> siempre suena igual, así que se puede tocar: el teclado entero es un instrumento de 27 sonidos emparentados. Con los patrones (PLAY), cada nota también trae su variante.',
'The <b>same key</b> always sounds the same, so you can play it: the whole keyboard is an instrument of 27 related sounds. With the patterns (PLAY), each note brings its variant too.')}</p></div></div>
<ul>
<li>{B['PRESET']}: {t('dados nuevos = circuito nuevo y otras 27 variantes.', 'new dice = a new circuit and 27 other variants.')}</li>
<li>{B['K1']}–{B['K4']}: {t('siguen doblando el circuito, y todas las variantes lo siguen.', 'still bend the circuit, and every variant follows it.')}</li>
<li>{t('Las cajas <b>bloqueadas</b> en PATCH no cambian en ninguna variante.', 'Boxes <b>held</b> on PATCH do not change in any variant.')}</li>
</ul>
''')

    # ------------------------------------------------------------------ mix
    sec('MIX', 'MIX', f'''
<p>{t('Pulsa {0}. Las cuatro pistas con su grupo, su criatura y su nivel. {1} elige la pista, {2} cambia su grupo.'.format(B['HOME'], B['SELECT'], B['ALGO']), 'Press {0}. The four tracks with their group, creature and level. {1} picks the track, {2} changes its group.'.format(B['HOME'], B['SELECT'], B['ALGO']))}</p>
{table(['', t('Perilla', 'Knob')], [
 [B['K1'], t('LEVEL: volumen de la pista.', 'LEVEL: the track\'s volume.')],
 [B['K2'], t('PAN: izquierda / derecha.', 'PAN: left / right.')],
 [B['K3'], t('LIFE: qué tan ocupado es su patrón al tocar sola.', 'LIFE: how busy its pattern is when it plays by itself.')],
 [B['K4'], t('VARY: cuánto se desvía el patrón cada vez.', 'VARY: how much the pattern drifts each time round.')],
])}
<p>{t('{0} + las primeras cuatro teclas blancas duermen o despiertan las pistas 1–4.'.format(B['HOME']), '{0} + the first four white keys put tracks 1–4 to sleep or wake them.'.format(B['HOME']))}</p>
''')

    # ------------------------------------------------------------------ evolve
    sec('EVOLVE: criar sonidos', 'EVOLVE: breeding sounds', f'''
<div class="two">{shot('shots/m05-evolve.png', 'Cuatro hijos, cada uno su criatura y su ADN.', 'Four children, each its creature and its DNA.')}
<div><p>{t('Pulsa {0}: el sonido tiene cuatro hijos, de parecidos (CLOSE) a salvajes (WILD). La tira de colores es su ADN: muestra qué cajas cambiaron.'.format(B['ARP']), 'Press {0}: the sound has four children, from close (CLOSE) to wild (WILD). The coloured strip is their DNA: it shows which boxes changed.'.format(B['ARP']))}</p>
<ul>
<li>{B['SELECT']}: {t('escuchar otro hijo (se toca y se dobla).', 'hear another child (play it, bend it).')}</li>
<li>{B['ARP']} {t('otra vez: quedarse con ese hijo y criar cuatro suyos.', 'again: keep that child and breed four of its own.')}</li>
<li>{B['EDIT']}: {t('quedarse con ese hijo y volver al circuito.', 'keep that child and go back to the circuit.')}</li>
<li>{B['PRESET']}: {t('otros cuatro hijos.', 'four other children.')}</li>
<li>{B['ALGO']}: {t('qué tanto se alejan de sus padres.', 'how far they stray from their parent.')}</li>
</ul></div></div>
''')

    # ------------------------------------------------------------------ patch
    sec('PATCH: editar el circuito a mano', 'PATCH: editing the circuit by hand', f'''
<div class="two">{shot('shots/m06-patch.png', 'Una caja elegida (azul) y su panel.', 'A chosen box (blue) and its panel.')}
{shot('shots/m07-patch-held.png', 'Una caja editada queda bloqueada (HELD, candado naranja).', 'An edited box is held (HELD, orange padlock).')}</div>
<p>{t('Pulsa {0}. Cada sonido tiene hasta <b>24 cajas</b>. Abajo del lienzo, el panel muestra la caja elegida, si está libre o bloqueada, y sus entradas.'.format(B['ENV']), 'Press {0}. Each sound has up to <b>24 boxes</b>. Under the canvas, the panel shows the chosen box, whether it is free or held, and its inlets.'.format(B['ENV']))}</p>
{table([t('Control', 'Control'), t('En PATCH', 'On PATCH')], [
 [B['SELECT'], t('Elige la caja (también las vacías, para poner una nueva).', 'Picks the box (empty ones too, to put a new one).')],
 [B['ALGO'], t('Cambia qué objeto es (girar rápido salta varios). Vaciar una caja la quita.', 'Changes which object it is (a fast turn jumps several). Emptying a box removes it.')],
 [B['PRESET'], t('Su variante: el sample, el tipo de filtro de <code>biquad~</code> o la fórmula de <code>fexpr~</code>.', 'Its variant: the sample, <code>biquad~</code>\'s filter type or <code>fexpr~</code>\'s formula.')],
 [f"{B['K1']}–{B['K3']}", t('Los valores de sus entradas.', 'Its inlets\' values.')],
 [B['K4'], t('El cable que entra a la última entrada que moviste.', 'The cable into the last inlet you turned.')],
 [B['ENV'], t('Bloquear / soltar la caja.', 'Hold / free the box.')],
])}
<p>{t('<b>Bloquear</b>: toda caja que editas queda bloqueada sola. Las cajas bloqueadas sobreviven a los dados, a las mutaciones y a las variantes de EXPERIMENTAL: así armas un sonido a mano y dejas que la máquina invente el resto alrededor.',
'<b>Holding</b>: every box you edit is held by itself. Held boxes survive the dice, the mutations and the EXPERIMENTAL variants: you build part of a sound by hand and let the machine invent the rest around it.')}</p>
''')

    sec('Los objetos', 'The objects', f'''
<p>{t('98 objetos en total. Los nombres son los de Pure Data vanilla cuando existen; los objetos de control (<code>metro</code>, <code>random</code>…) corren a velocidad de señal: un “bang” es un pulso que sube.',
'98 objects in all. The names are Pure Data vanilla\'s where they exist; the control objects (<code>metro</code>, <code>random</code>…) run at signal rate: a “bang” is a rising pulse.')}</p>
{table([t('Familia', 'Family'), t('Objetos', 'Objects')], [
 [t('Fuentes', 'Sources'), '<code>osc~ saw~ pulse~ phasor~ noise~ dust~ lorenz~ logis~ bytebeat~ wtbl~ super~ organ~ piano~ vox~ sig~ cos~ paf~ henon~</code>'],
 [t('Físicos y samples', 'Physical and samples'), '<code>pluck~ blow~ modal~ vowel~ tabplay~ slice~ grain~ break~ tabread4~ tabosc4~</code>'],
 [t('Matemática', 'Maths'), '<code>+~ -~ *~ /~ min~ max~ clip~ pow~ exp~ log~ sqrt~ %~ abs~ wrap~ fold~ tanh~ crush~ mtof~ ftom~ dbtorms~ mix~</code>'],
 [t('Filtros', 'Filters'), '<code>lop~ hip~ bp~ vcf~ biquad~ bob~ slop~ rpole~ rzero~ cpole~ rzero_rev~</code>'],
 [t('Retardo y desplazadores', 'Delay and shifters'), '<code>delread~ vd~ lrshift~ pitchshift~ freqshift~</code>'],
 [t('Envolventes y análisis', 'Envelopes and analysis'), '<code>adsr~ decay~ slew~ line~ vline~ env~ threshold~ bonk~ sigmund~ sah~ samphold~ &gt;~ count~</code>'],
 [t('Control', 'Control'), '<code>metro random drunk delay spigot select moses</code>'],
 [t('A la manera de SuperCollider', 'In SuperCollider\'s manner'), '<code>gendy~ maps~ ringz~ blip~ formant~ lfnoise~</code>'],
 [t('Cinta (circuitos FX)', 'Tape (FX circuits)'), '<code>reverse~ shatter~ glitch~ melt~</code>'],
 [t('Fórmulas', 'Formulas'), t('<code>fexpr~</code> con 8 fórmulas recursivas (TWO POLES, SINE LOOP, HOT LOOP, TIMES LOOP, SMOOTH, PEAK, FOLD, SQUARE MAP).', '<code>fexpr~</code> with 8 recursive formulas (TWO POLES, SINE LOOP, HOT LOOP, TIMES LOOP, SMOOTH, PEAK, FOLD, SQUARE MAP).')],
])}
<p>{t('<code>biquad~</code> tiene seis tipos: LOW PASS, HIGH PASS, BAND PASS, NOTCH, PEAK, ALL PASS.', '<code>biquad~</code> has six types: LOW PASS, HIGH PASS, BAND PASS, NOTCH, PEAK, ALL PASS.')}</p>
{table([t('Objeto', 'Object'), t('Qué hace', 'What it does')], [
 ['<code>paf~</code>', t('El oscilador de formantes de Miller Puckette: un pico de vocal en cualquier nota. CENTRE es dónde está el pico, BW qué tan angosto.', 'Miller Puckette\'s formant oscillator: a vowel\'s peak on any note. CENTRE is where the peak sits, BW how narrow it is.')],
 ['<code>freqshift~</code>', t('<code>hilbert~</code> y un seno complejo: mueve todos los parciales los mismos Hz. Lento es un “barber pole”; rápido, metal y campanas raras.', '<code>hilbert~</code> and a complex sine: moves every partial by the same Hz. Slow, a barber pole; fast, metal and strange bells.')],
 ['<code>blow~</code>', t('Una lengüeta sobre un tubo (una guía de onda): clarinetes, flautas, botellas. BREATH es el soplo (la envolvente), TONE el aire y el brillo.', 'A reed on a bore (a waveguide): clarinets, flutes, bottles. BREATH is the blowing (the envelope), TONE the air and the brightness.')],
 ['<code>pitchshift~</code>', t('El transpositor de Pd: dos lecturas que se deslizan en un retardo, cruzadas. ±12 semitonos sin cambiar el tiempo.', 'Pd\'s pitch shifter: two taps sliding through a delay, crossfaded. ±12 semitones without changing the time.')],
 ['<code>henon~</code>', t('El mapa de Hénon, un caos que da un paso en cada tic de su reloj; a la velocidad de la nota es un zumbido afinado.', 'The Hénon map, a chaos that steps at each tick of its clock; at the note\'s rate it is a tuned buzz.')],
])}
<p>{t('<b>Cómo los usan los dados.</b> Además de las fuentes de siempre, los circuitos pueden empezar desde cuatro fuentes hechas con estos objetos: <b>TABLE</b> (un trozo de un sample tocado como onda, <code>tabosc4~</code>, o un seno leído a través del sample, <code>tabread4~</code>), <b>EARS</b> (un circuito que escucha a otro suyo: <code>bonk~</code> oye sus golpes y pulsa una cuerda, <code>sigmund~</code> sigue su tono y canta con él, <code>env~</code> y <code>threshold~</code> abren una compuerta o un filtro), <b>MATH</b> (distorsión de fase con <code>pow~</code> y <code>cos~</code> como los Casio CZ, sync con <code>wrap~</code>, divisiones y curvas) y <b>BLOW</b> (<code>blow~</code>). Las voces a veces usan <code>paf~</code>, y después de un sonido puede venir <code>freqshift~</code> o <code>pitchshift~</code>. En la app, la página RECIPES tiene un control para cada una.',
'<b>How the dice use them.</b> Besides the usual sources, circuits can start from four made of these objects: <b>TABLE</b> (a piece of a sample played as a wave, <code>tabosc4~</code>, or a sine read through the sample, <code>tabread4~</code>), <b>EARS</b> (a circuit that listens to another of its own: <code>bonk~</code> hears its hits and plucks a string, <code>sigmund~</code> follows its pitch and sings along, <code>env~</code> and <code>threshold~</code> open a gate or a filter), <b>MATH</b> (phase distortion with <code>pow~</code> and <code>cos~</code> like the Casio CZ, a <code>wrap~</code> sync, divisions and curves) and <b>BLOW</b> (<code>blow~</code>). Voices sometimes use <code>paf~</code>, and <code>freqshift~</code> or <code>pitchshift~</code> may come after a sound. In the app, the RECIPES page has a control for each.')}</p>
''')

    # ------------------------------------------------------------------ space
    sec('SPACE: eco, nube y efecto de pista', 'SPACE: echo, cloud and track effect', f'''
<div class="two">{shot('shots/m08-space.png', 'SPACE, fila SENDS.', 'SPACE, SENDS row.')}
<div><p>{t('Pulsa {0}. {1} elige la fila:'.format(B['FX'], B['SELECT']), 'Press {0}. {1} picks the row:'.format(B['FX'], B['SELECT']))}</p>
{table([t('Fila', 'Row'), 'K1', 'K2', 'K3', 'K4'], [
 ['SENDS', 'ECHO', 'SPACE', 'DUCK', 'RETURN'],
 ['ECHO', 'TIME', 'FDBK', 'TONE', 'WOW'],
 ['CLOUD', 'SIZE', 'DECAY', 'TONE', 'FREEZE'],
 ['INSERT', t('las del circuito FX', 'the FX circuit\'s'), '', '', 'MIX'],
 ['MASTER FX', t('las del circuito FX', 'the FX circuit\'s'), '', '', 'MIX'],
])}</div></div>
<ul>
<li>{t('<b>SENDS</b>: cuánto manda la pista al eco y a la nube; DUCK baja los efectos cuando pega el bombo (pista 1); RETURN, el volumen de los efectos.', '<b>SENDS</b>: how much the track sends to the echo and the cloud; DUCK dips the effects when the kick hits (track 1); RETURN, the effects\' level.')}</li>
<li>{t('<b>ECHO</b>: eco de cinta en tiempo musical (1/16 a 1/2), con wow.', '<b>ECHO</b>: tape echo in musical time (1/16 to 1/2), with wow.')}</li>
<li>{t('<b>CLOUD</b>: reverb de nube; FREEZE la congela.', '<b>CLOUD</b>: cloud reverb; FREEZE freezes it.')}</li>
<li>{t('<b>INSERT</b> y <b>MASTER FX</b>: el circuito FX de la pista y el del master (abajo).', '<b>INSERT</b> and <b>MASTER FX</b>: the track\'s FX circuit and the master\'s (below).')}</li>
</ul>
''')

    # ------------------------------------------------------------------ fx circuits
    sec('Ideas de SuperCollider', 'SuperCollider ideas', f'''
<p>{t('SuperCollider no puede correr dentro del FM-1, pero algunas de sus mejores ideas sí, escritas de nuevo como cajas propias del FM-1. Sirven para sonidos que <b>no se repiten igual</b>: cada nota, cada vuelta, un poco distinta.',
'SuperCollider cannot run inside the FM-1, but some of its best ideas can, written anew as the FM-1\'s own boxes. They are for sounds that <b>never come out quite the same</b>: each note, each time round, a little different.')}</p>
{table([t('Objeto', 'Object'), t('Qué hace', 'What it does')], [
 ['<code>gendy~</code>', t('Síntesis estocástica (la idea de Xenakis): una onda de seis puntos que caminan al azar en altura y en tiempo. Poco movimiento es un tono que respira; mucho, un rugido. FREQ, AMP, TIME.', 'Stochastic synthesis (Xenakis\' idea): a wave of six points that wander at random in height and in time. A little wandering is a breathing tone; a lot, a roar. FREQ, AMP, TIME.')],
 ['<code>maps~</code>', t('Cinco mapas caóticos que dan un paso en cada tic de su reloj: LATOOCARFIAN, STANDARD, GINGERBREAD, CUSP y CRACKLE. Lento es una voz de control loca; a velocidad de audio, ruido con forma. CLOCK, A, B.', 'Five chaotic maps that step at each tick of their clock: LATOOCARFIAN, STANDARD, GINGERBREAD, CUSP and CRACKLE. Slow, a crazy control voice; at audio rate, shaped noise. CLOCK, A, B.')],
 ['<code>ringz~</code>', t('Un resonador que suena cuando algo lo golpea: con <code>dust~</code> son gotas, campanas de vidrio, madera. IN, FREQ, DECAY.', 'A resonator that rings when something strikes it: with <code>dust~</code>, drops, glass bells, wood. IN, FREQ, DECAY.')],
 ['<code>blip~</code>', t('Pulsos con un número exacto de armónicos (sin aliasing): de un seno a un zumbido brillante. FREQ, HARMS.', 'Pulses with an exact number of harmonics (no aliasing): from a sine to a bright buzz. FREQ, HARMS.')],
 ['<code>formant~</code>', t('Un grano de seno en el formante, uno por periodo de la nota: vocales y voces de tubo. FREQ, FORMNT, WIDTH.', 'A sine grain at the formant, one each period of the note: vowels and tube voices. FREQ, FORMNT, WIDTH.')],
 ['<code>lfnoise~</code>', t('Azar lento: STEPS (escalones), LINES (rampas) o CURVES (suave). Para que todo se mueva solo sin un LFO que se repite. FREQ, DEPTH.', 'Slow randomness: STEPS, LINES or CURVES (smooth). To make things move by themselves without a repeating LFO. FREQ, DEPTH.')],
])}
{shot('shots/m23-stochastic.png', 'Un sonido STOCHASTIC: su circuito con cajas a la manera de SuperCollider.', 'A STOCHASTIC sound: its circuit with boxes in SuperCollider\'s manner.')}
<p>{t('<b>Grupos Pd y grupos SC.</b> Los grupos de siempre (BEAT, GLITCH, LEAD, DRONE, ACID, RAVE, KEYS, VOX, BREAKS, MELODY, DUNGEON, 80S, 90S, INSTRUMENTS) son <b>solo Pure Data</b>: nunca traen estas cajas ni patrones. Las cajas SC viven en sus propios grupos: <b>EXPERIMENTAL, MUTABLE, GRANULAR, STOCHASTIC y NATURE</b>. En NATURE y GRANULAR se mezclan libremente: la mitad de las tiradas pasan por algo de SC al salir (un <code>ringz~</code> que la sigue, un filtro que vaga con <code>lfnoise~</code>, un trémolo caótico de <code>maps~</code>, la aspereza de <code>gendy~</code> o una voz SC al lado). En MIX, la celda de un grupo con SC lleva la marca <b>SC</b>.',
'<b>Pd groups and SC groups.</b> The usual groups (BEAT, GLITCH, LEAD, DRONE, ACID, RAVE, KEYS, VOX, BREAKS, MELODY, DUNGEON, 80S, 90S, INSTRUMENTS) are <b>Pure Data only</b>: they never bring these boxes or patterns. The SC boxes live in their own groups: <b>EXPERIMENTAL, MUTABLE, GRANULAR, STOCHASTIC and NATURE</b>. In NATURE and GRANULAR they mix in freely: half the rolls go through something of SC\'s on the way out (a <code>ringz~</code> it strikes, a filter wandering on <code>lfnoise~</code>, a chaotic <code>maps~</code> tremolo, <code>gendy~</code> roughness or an SC voice beside it). On MIX, the cell of a group with SC shows an <b>SC</b> mark.')}</p>
<p>{t('<b>SC en un grupo Pd, si quieres.</b> En MIX, pulsa {0} otra vez (y suéltalo) para pasar por cuatro estados del grupo de la pista elegida: <b>PD ONLY</b> (todo Pure Data), <b>SC FX</b> (sonidos Pd con efectos SC), <b>SC SOUNDS</b> (sonidos SC con efectos normales) y <b>SC SOUNDS+FX</b>. Al cambiar, la pista tira los dados de lo que cambió para que lo oigas. Se guarda en el FM-1 con las recetas; en la app son <b>SC SOUNDS</b> y <b>SC FX</b> en RECIPES, y el control <b>SC</b> dice cuánto.'.format(B['HOME']),
'<b>SC in a Pd group, if you like.</b> On MIX, press {0} again (and let go) to step the chosen track\'s group through four states: <b>PD ONLY</b> (all Pure Data), <b>SC FX</b> (Pd sounds with SC effects), <b>SC SOUNDS</b> (SC sounds with the usual effects) and <b>SC SOUNDS+FX</b>. On each change the track rolls the dice for what changed, so you hear it. It is kept on the FM-1 with the recipes; in the app they are <b>SC SOUNDS</b> and <b>SC FX</b> on RECIPES, and the <b>SC</b> control says how much.'.format(B['HOME']))}</p>
<p>{t('<b>Patrones.</b> STOCHASTIC, y a veces EXPERIMENTAL y MUTABLE, tocan un <b>patrón</b> como el <code>Pbind</code> de SuperCollider: las duraciones salen de una lista con pesos, las notas de una serie, un orden barajado, un paseo o un azar que no repite, y cada vez que el patrón vuelve al principio se sortea otra vez. El sonido guarda el patrón; lo que cambia es cada vuelta.',
'<b>Patterns.</b> STOCHASTIC, and sometimes EXPERIMENTAL and MUTABLE, play a <b>pattern</b> like SuperCollider\'s <code>Pbind</code>: durations come from a weighted list, notes from a series, a shuffle, a walk or a random that never repeats, and each time the pattern comes round it is drawn again. The sound keeps the pattern; what changes is each time round.')}</p>
<p>{t('<b>Código SC en la app.</b> En PATCH, OPEN .PD/.SCD abre un archivo <code>.scd</code>, y PASTE SC lee el código copiado: un <code>SynthDef</code>, un <code>{{ }}.play</code> o un <code>Ndef</code>. Las UGens que el FM-1 tiene (SinOsc, Saw, Pulse, WhiteNoise, Dust, Impulse, LFNoise0/1/2, Gendy1, LatoocarfianN, StandardN, GbmanN, CuspN, Crackle, HenonN, Blip, Formant, Ringz, RLPF, LPF, HPF, BPF, MoogFF, CombN, DelayN, FreqShift, PitchShift, Pluck, Decay, Lag, Latch) se vuelven cajas, con <code>mul</code>, <code>add</code>, <code>.range</code> y <code>.tanh</code>. <code>freq</code> es la nota, <code>amp</code> la velocidad, <code>gate</code> la compuerta; <code>Env.perc</code> vuelve percusiva la envolvente. Lo que no tiene se nombra en la barra de estado.',
'<b>SC code in the app.</b> On PATCH, OPEN .PD/.SCD opens a <code>.scd</code> file, and PASTE SC reads code you copied: a <code>SynthDef</code>, a <code>{{ }}.play</code> or an <code>Ndef</code>. The UGens the FM-1 has (SinOsc, Saw, Pulse, WhiteNoise, Dust, Impulse, LFNoise0/1/2, Gendy1, LatoocarfianN, StandardN, GbmanN, CuspN, Crackle, HenonN, Blip, Formant, Ringz, RLPF, LPF, HPF, BPF, MoogFF, CombN, DelayN, FreqShift, PitchShift, Pluck, Decay, Lag, Latch) become boxes, with <code>mul</code>, <code>add</code>, <code>.range</code> and <code>.tanh</code>. <code>freq</code> is the note, <code>amp</code> the velocity, <code>gate</code> the gate; <code>Env.perc</code> makes the envelope percussive. Whatever it lacks is named in the status line.')}</p>
<pre>SynthDef(\\bell, {{ |freq = 440, amp = 0.3|
  var sig = Ringz.ar(Dust.ar(3) * 0.5, freq * 2, 0.4);
  sig = RLPF.ar(sig, LFNoise1.kr(0.5).range(400, 3000), 0.2).tanh;
  Out.ar(0, Pan2.ar(sig * amp * EnvGen.kr(Env.perc(0.01, 1))));
}}).add;</pre>
''')

    # ------------------------------------------------------------------ fx circuits
    sec('Circuitos FX', 'FX circuits', f'''
<p>{t('<b>Apagados de fábrica (0.2.3).</b> Cada sonido trae su propio <b>efecto ligero</b> (ECHO, COMB, DECIM, STUTTER, RING, CODEC, CHORUS o PHASER), y eso es lo que suena. El circuito FX de una pista o del master es un extra que <b>tú enciendes</b>: en las filas INSERT o MASTER FX, pulsa {0} otra vez; abajo a la izquierda dice <b>OFF</b> mientras está apagado. Hay <b>dos encendidos como máximo</b>, y si el CPU pasa de 90% durante un segundo, el FM-1 apaga el más caro para que el sonido no se corte. Si el CPU ya está alto, no deja encender otro.'.format(B['FX']), '<b>Off from the factory (0.2.3).</b> Each sound carries its own <b>light effect</b> (ECHO, COMB, DECIM, STUTTER, RING, CODEC, CHORUS or PHASER), and that is what you hear. A track\'s or the master\'s FX circuit is an extra <b>you turn on</b>: on the INSERT or MASTER FX rows, press {0} again; bottom left says <b>OFF</b> while it is off. <b>Two at most</b> can be on, and if the CPU stays over 90% for a second, the FM-1 turns off the dearest one so the sound never breaks up. If the CPU is already high, it won\'t let you turn another on.'.format(B['FX']))}</p>
<div class="two">{shot('shots/m09-insert.png', 'El circuito FX de una pista: inlet~, el efecto, mix~ y outlet~.', 'A track\'s FX circuit: inlet~, the effect, mix~ and outlet~.')}
<div><p>{t('Cada pista y el master pasan por su propio circuito de Pure Data. Empieza en <code>inlet~</code> (lo que suena), pasa por el efecto y termina en <code>mix~</code>, que mezcla seco y mojado con K4, antes de <code>outlet~</code>. En las filas INSERT (la pista elegida) y MASTER FX (después del eco y la nube):', 'Each track and the master run through a Pure Data circuit of their own. It starts at <code>inlet~</code> (what plays), goes through the effect and ends in <code>mix~</code>, dry and wet on K4, before <code>outlet~</code>. On the INSERT row (the chosen track) and the MASTER FX row (after the echo and the cloud):')}</p>
<ul>
<li>{t('{0}: un circuito nuevo con los dados; hacia atrás, el de antes.'.format(B['PRESET']), '{0}: a new circuit from the dice; backwards, the one before.'.format(B['PRESET']))}</li>
<li>{t('{0}: lo muta (más rápido, más); hacia atrás, como estaba.'.format(B['ALGO']), '{0}: mutates it (faster, more); backwards, as it was.'.format(B['ALGO']))}</li>
<li>{t('K1..K3: lo que importa en ese circuito (sus nombres arriba de las barras); K4: la mezcla.', 'K1..K3: what matters in that circuit (their names over the bars); K4: the mix.')}</li>
<li>{t('{0}: lo abre caja por caja, como PATCH: cada objeto, sus números, sus cables (también <code>inlet~</code>).'.format(B['ENV']), '{0}: opens it box by box, as PATCH: each object, its numbers, its cables (<code>inlet~</code> too).'.format(B['ENV']))}</li>
</ul></div></div>
<p>{t('Los dados arman el circuito desde una familia. Los efectos de antes son familias ahora (SLAP, COMB, CRUSH, RING, CHORUS, PHASER), junto con WAH, DIRT y SHIFT, y cuatro cajas nuevas de cinta, para sonidos rotos y raros:', 'The dice build the circuit from a family. The effects from before are families now (SLAP, COMB, CRUSH, RING, CHORUS, PHASER), with WAH, DIRT and SHIFT, and four new tape boxes, for broken, strange sounds:')}</p>
{table([t('Objeto', 'Object'), t('Qué hace', 'What it does')], [
 ['<code>reverse~</code>', t('Graba lo que oye y lo devuelve en trozos al revés, al azar; a veces una octava abajo o arriba. LENGTH, CHANCE.', 'Records what it hears and plays it back in chunks backwards, at random; sometimes an octave down or up. LENGTH, CHANCE.')],
 ['<code>shatter~</code>', t('El tono salta: octavas, quintas, saltos al azar, a veces glissando, a veces la caída del robot. RANGE, RATE.', 'The pitch jumps: octaves, fifths, random leaps, sometimes gliding, sometimes the robot\'s drop. RANGE, RATE.')],
 ['<code>glitch~</code>', t('Repeticiones que se acortan, congelados de un grano, la cinta que se para. CHANCE, SIZE.', 'Repeats that get shorter, one-grain freezes, the tape stopping. CHANCE, SIZE.')],
 ['<code>melt~</code>', t('Una cinta que se derrite: wow borracho, flutter, cortes, el agudo que se cae y bits que se pierden. WOW, LOSS.', 'A melting tape: drunk wow, flutter, dropouts, the treble sagging and bits lost. WOW, LOSS.')],
])}
<p>{t('La familia FREAK encadena dos o tres de ellas. El circuito puede moverse solo con el tiempo (<code>r note</code> es el pulso, <code>r gate</code> su mitad), con el nivel de la pista o con sus LFOs; las perillas FX de un sonido empujan las del circuito de su pista. ROLL ALL tira también los cinco circuitos. El proyecto los guarda enteros; una canción guardada guarda la familia, los dados y las perillas de cada uno.', 'The FREAK family chains two or three of them. The circuit can move by itself with the tempo (<code>r note</code> is the beat, <code>r gate</code> its first half), with the track\'s level or with its LFOs; a sound\'s FX knobs push its track\'s circuit\'s. ROLL ALL rolls the five circuits too. The project keeps them whole; a saved song keeps each one\'s family, dice and knobs.')}</p>
<p>{t('<b>Dos clases de efectos</b> (en los circuitos FX que enciendes). Los grupos Pd usan los efectos de siempre (SLAP, COMB, CRUSH, RING, CHORUS, PHASER, WAH, DIRT, SHIFT). Los grupos SC (EXPERIMENTAL, MUTABLE, GRANULAR, STOCHASTIC, NATURE) usan sobre todo los raros: las cuatro cajas de cinta, FREAK y tres familias con cajas SC: <b>RINGZ</b> (dos resonadores que el sonido golpea), <b>DRIFT</b> (un filtro resonante que vaga con <code>lfnoise~</code>) y <b>CHAOS</b> (un trémolo caótico de <code>maps~</code>). El master usa siempre efectos suaves de los de siempre. Si cambias una pista a un grupo Pd y su efecto era raro, se le tira uno normal.', '<b>Two kinds of effects</b> (in the FX circuits you turn on). The Pd groups use the usual effects (SLAP, COMB, CRUSH, RING, CHORUS, PHASER, WAH, DIRT, SHIFT). SC\'s groups (EXPERIMENTAL, MUTABLE, GRANULAR, STOCHASTIC, NATURE) mostly use the strange ones: the four tape boxes, FREAK and three families of SC boxes: <b>RINGZ</b> (two resonators the sound strikes), <b>DRIFT</b> (a resonant filter wandering on <code>lfnoise~</code>) and <b>CHAOS</b> (a chaotic <code>maps~</code> tremolo). The master always uses mild usual ones. Turn a track to a Pd group while its effect is a strange one, and it gets a usual one.')}</p>
''')

    # ------------------------------------------------------------------ lfo
    sec('LFO: movimiento, granos y resample', 'LFO: motion, grains and resample', f'''
<div class="two">{shot('shots/m21-lfo.png', 'LFO: los dos LFOs dibujados mientras se mueven; abajo las perillas de la fila.', 'LFO: the two LFOs drawn as they move; the row\'s knobs below.')}
<div><p>{t('Pulsa {0}. La página es del sonido de la pista elegida. {1} elige la fila:'.format(B['LFO'], B['SELECT']), 'Press {0}. The page belongs to the chosen track\'s sound. {1} picks the row:'.format(B['LFO'], B['SELECT']))}</p>
{table([t('Fila', 'Row'), 'K1', 'K2', 'K3', 'K4'], [
 ['LFO 1 / LFO 2', 'SHAPE', 'RATE', 'FADE', 'RETRIG'],
 ['GRAIN', 'POS', 'DENSE', 'SCAN', 'PITCH'],
])}</div></div>
<ul>
<li>{t('<b>SHAPE</b>: SINE, TRI, SAW, SQUARE, S&amp;H o DRUNK (un paseo al azar). <b>RATE</b>: libre, de 0.02 a 41 Hz. <b>FADE</b>: cuánto tarda en entrar después de cada nota. <b>RETRIG</b>: vuelve a empezar con cada nota.', '<b>SHAPE</b>: SINE, TRI, SAW, SQUARE, S&amp;H or DRUNK (a random walk). <b>RATE</b>: free, 0.02 to 41 Hz. <b>FADE</b>: how long it takes to come in after each note. <b>RETRIG</b>: starts again with each note.')}</li>
<li>{t('{0} otra vez: el LFO de la fila <b>va al tempo</b> (BPM): RATE elige entonces una duración, de 1/16 a 4 compases. Otra vez: libre, a la velocidad más parecida.'.format(B['LFO']), '{0} again: the row\'s LFO <b>goes on the tempo</b> (BPM): RATE then picks a length, 1/16 to 4 bars. Again: free, at the nearest speed.'.format(B['LFO']))}</li>
<li>{t('<b>GRAIN</b>: la nube de granos del circuito. POS dónde lee en el sample, DENSE qué tan juntos y largos, SCAN qué tan rápido recorre el sample, PITCH su tono. Si el sonido no tiene granos, las perillas duermen.', '<b>GRAIN</b>: the circuit\'s cloud of grains. POS where it reads in the sample, DENSE how close and long, SCAN how fast it sweeps the sample, PITCH its pitch. If the sound has no grains, the knobs sleep.')}</li>
</ul>
<div class="two">{shot('shots/m22-granular.png', 'GRANULAR: un sonido nuevo hecho de granos del anterior (U1).', 'GRANULAR: a new sound made of grains of the one before (U1).')}
<div>{table([t('Control', 'Control'), t('En LFO', 'On LFO')], [
 [f"{B['ALGO']} →", t('<b>GRANULAR</b>: hace RESAMPLE del sonido a una ranura de usuario y arma un sonido nuevo, en el grupo y estilo de la pista, con una nube de granos de esa grabación.', '<b>GRANULAR</b>: resamples the sound into a user slot and makes a new sound, in the track\'s group and style, from a cloud of grains of that recording.')],
 [f"{B['PRESET']} →", t('<b>MOVIMIENTO</b>: dados solo para los LFOs y a dónde van (filtro, nivel, paneo, efecto…). El timbre se queda.', '<b>MOTION</b>: dice for the LFOs alone and where they go (filter, level, pan, effect…). The tone stays.')],
 [f"{B['ALGO']} ← / {B['PRESET']} ←", t('Deshacer: el sonido de antes.', 'Undo: the sound before.')],
 [B['REC'], t('<b>RESAMPLE</b>, esté sonando o no (puede cortar el audio un instante mientras graba en la memoria).', '<b>RESAMPLE</b>, playing or not (the sound may stop for a moment while it writes the memory).')],
])}</div></div>
<p class="note">{t('Las ranuras de usuario son 8 (U1–U8). Cuando se llenan, la siguiente grabación reemplaza a la más vieja. Los dados de cualquier pista también pueden usar tus grabaciones.', 'There are 8 user slots (U1–U8). When they are full, the next recording replaces the oldest. Any track\'s dice may use your recordings too.')}</p>
''')

    # ------------------------------------------------------------------ global
    sec('GLOBAL', 'GLOBAL', f'''
<p>{t('Pulsa {0}; {1} elige la fila.'.format(B['GLO'], B['SELECT']), 'Press {0}; {1} picks the row.'.format(B['GLO'], B['SELECT']))}</p>
{table([t('Fila', 'Row'), 'K1', 'K2', 'K3', 'K4'], [
 ['PAULA', t('PAULA: salida de 4 canales 8 bits', 'PAULA: 4-channel 8-bit output'), 'RATE', t('LED (filtro)', 'LED (filter)'), 'STEREO'],
 ['MASTER', 'DRIVE', 'A500', 'TEMPO', 'LOAD TEST'],
 ['HARMONY', t('KEY (tonalidad)', 'KEY'), t('MODE (modo)', 'MODE'), t('CHORDS (compases por acorde)', 'CHORDS (bars a chord)'), t('PROG (progresión)', 'PROG (progression)')],
 ['SYNC', t('EXT CLOCK: seguir reloj MIDI', 'EXT CLOCK: follow MIDI clock'), t('CLOCK OUT: mandar reloj', 'CLOCK OUT: send clock'), t('NOTES OUT: mandar notas', 'NOTES OUT: send notes'), t('STEMS: pistas por USB', 'STEMS: tracks over USB')],
 ['STYLE', 'STYLE', 'TEMPO', t('ROLL ALL: cuatro pistas nuevas', 'ROLL ALL: four new tracks'), 'BPM FOLLOWS'],
 ['VIDEO', t('VIDEO: encender', 'VIDEO: on'), t('CHANNEL: canal MIDI', 'CHANNEL: MIDI channel'), 'LEVELS CC', 'USB PULSE'],
])}
<div class="two">{shot('shots/m12-glo-style.png', 'STYLE inclina los dados: TECHNO, RAVE, HAPPY, JUNGLE, ORGANIC, AMBIENT o EXPER (tal cual).', 'STYLE leans the dice: TECHNO, RAVE, HAPPY, JUNGLE, ORGANIC, AMBIENT or EXPER (as built).')}
{shot('shots/m11-glo-harmony.png', 'HARMONY: la tonalidad y los acordes que siguen LEAD, DRONE y KEYS.', 'HARMONY: the key and chords LEAD, DRONE and KEYS follow.')}</div>
''')

    # ------------------------------------------------------------------ bank / play / rec
    sec('BANCO, PLAY y REC', 'BANK, PLAY and REC', f'''
<div class="two">{shot('shots/m14-bank.png', 'El banco: 32 sonidos, cada uno su tag.', 'The bank: 32 sounds, each its tag.')}
<div><p><b>{t('BANCO', 'BANK')}</b> ({B['SAVE']}): {t('32 ranuras. {0} o {1} elige la ranura, {2} guarda ahí el sonido de la pista, {3} lo carga en la pista.'.format(B['SELECT'], B['PRESET'], B['SAVE'], B['EDIT']), '32 slots. {0} or {1} picks the slot, {2} keeps the track\'s sound there, {3} loads it into the track.'.format(B['SELECT'], B['PRESET'], B['SAVE'], B['EDIT']))}</p>
<p><b>PLAY</b>: {t('las pistas tocan sus patrones vivos (golpes euclidianos, glitches con redobles, melodías que caminan por la escala, acordes largos…), al tempo de GLOBAL.', 'the tracks play their living patterns (euclidean hits, glitches with ratchets, melodies walking the scale, long chords…), at GLOBAL\'s tempo.')}</p>
<p><b>REC</b>:</p>
<ul>
<li>{t('<b>Tocando</b>: graba lo que tocas en los pasos de la pista (acento si pegas fuerte, slide si ligas). {0} borra sus pasos.'.format(B['PRESET']), '<b>While playing</b>: records what you play into the track\'s steps (accent when you hit hard, slide when you tie notes). {0} clears its steps.'.format(B['PRESET']))}</li>
<li>{t('<b>Detenido</b>: RESAMPLE. El sonido, doblado como está, se vuelve un sample (U1–U8) que los objetos de sample pueden usar.', '<b>Stopped</b>: RESAMPLE. The sound, bent as it is, becomes a sample (U1–U8) the sample objects can use.')}</li>
</ul></div></div>
''')

    # ------------------------------------------------------------------ songs
    sec('SONG: canciones generativas', 'SONG: generative songs', f'''
<div class="two">{shot('shots/m15-song.png', 'Cuatro escenas y la forma de la canción.', 'Four scenes and the song\'s form.')}
<div><p>{t('Pulsa {0}. Una canción son cuatro escenas — A INTRO, B RISE, C PEAK, D BREAK — y una <b>forma</b> generada que las recorre con transiciones suaves.'.format(B['SEQ']), 'Press {0}. A song is four scenes — A INTRO, B RISE, C PEAK, D BREAK — and a generated <b>form</b> that walks through them with smooth transitions.'.format(B['SEQ']))}</p>
<ul>
<li>{B['SELECT']}: {t('elige escena.', 'picks a scene.')} {B['SAVE']}: {t('captura los sonidos y la mezcla en ella (otra vez: vuelve a AUTO).', 'captures the sounds and the mix into it (again: back to AUTO).')}</li>
<li>{B['EDIT']}: {t('se queda en esa escena (otra vez: la forma sigue).', 'stays on that scene (again: the form walks on).')}</li>
<li>{B['PRESET']}: {t('otra forma / la anterior.', 'another form / the one before.')} {B['ALGO']}: {t('muta la forma / deshace.', 'mutates the form / undoes.')}</li>
<li>K1 LENGTH, K2 TRANS ({t('transición', 'transition')}), K3 EVOLVE ({t('cada 8 compases una pista puede mutar', 'every 8 bars a track may mutate')}), K4 SONG ({t('encender / apagar', 'on / off')}).</li>
<li>{B['REC']}: {t('una <b>toma</b>: la canción una vez desde el inicio, y se detiene sola.', 'a <b>take</b>: the song once from the top, then it stops by itself.')}</li>
</ul></div></div>
<div class="two">{shot('shots/m16-songs.png', 'SONGS: el banco de 8 canciones.', 'SONGS: the bank of 8 songs.')}
<div><p><b>SONGS</b> ({B['SEQ']} {t('otra vez', 'again')}): {t('8 canciones con sus sonidos. {0} elige, {1} guarda, {2} carga.'.format(B['SELECT'], B['SAVE'], B['EDIT']), '8 songs with their sounds. {0} picks, {1} keeps, {2} loads.'.format(B['SELECT'], B['SAVE'], B['EDIT']))}</p></div></div>
''')

    sec('DJ', 'DJ', f'''
<div class="two">{shot('shots/m17-dj.png', 'DJ: dos canciones del banco.', 'DJ: two songs from the bank.')}
<div><p>{t('{0} por tercera vez. El deck A es la canción que suena (o una ranura: {1}), el deck B una ranura del banco ({2}).'.format(B['SEQ'], B['ALGO'], B['PRESET']), '{0} a third time. Deck A is the song playing (or a slot: {1}), deck B a slot of the bank ({2}).'.format(B['SEQ'], B['ALGO'], B['PRESET']))}</p>
<ul>
<li>K1 CROSSFADE: {t('pasa las pistas de A a B una por una, a tiempo: DRONE, LEAD, GLITCH y al final BEAT.', 'hands the tracks from A to B one by one, on the beat: DRONE, LEAD, GLITCH and BEAT last.')}</li>
<li>K2 NUDGE, K3 FILTER A, K4 FILTER B ({t('izquierda pasa-bajos, derecha pasa-altos', 'left low pass, right high pass')}).</li>
<li>{B['EDIT']}: SYNC ({t('el tempo sigue al crossfader', 'the tempo follows the crossfader')}).</li>
<li>{t('Mantén {0} y gira {1}: scratch.'.format(B['REC'], B['SELECT']), 'Hold {0} and turn {1}: scratch.'.format(B['REC'], B['SELECT']))}</li>
</ul></div></div>
''')

    # ------------------------------------------------------------------ video
    sec('VIDEO: pulsos para un sintetizador de video', 'VIDEO: pulses for a video synth', f'''
<div class="two">{shot('shots/m13-glo-video.png', 'GLOBAL, fila VIDEO.', 'GLOBAL, VIDEO row.')}
<div><p>{t('En GLOBAL → VIDEO, {0} lo enciende. Todo sale por <b>USB-MIDI</b> en el canal elegido ({1}, por defecto 16):'.format(B['K1'], B['K2']), 'On GLOBAL → VIDEO, {0} turns it on. Everything goes out over <b>USB-MIDI</b> on the chosen channel ({1}, 16 by default):'.format(B['K1'], B['K2']))}</p>
{table([t('Mensaje', 'Message'), t('Cuándo', 'When')], [
 [t('Notas 36–39', 'Notes 36–39'), t('cada golpe de la pista 1–4, con su fuerza', 'each hit of track 1–4, with its velocity')],
 [t('Nota 48', 'Note 48'), t('cada tiempo', 'every beat')],
 [t('Nota 49', 'Note 49'), t('cada compás', 'every bar')],
 ['Program change', t('al cambiar de escena (0 INTRO … 3 BREAK)', 'on a scene change (0 INTRO … 3 BREAK)')],
 ['CC 20–23 / CC 24', t('nivel de cada pista / de la mezcla (K3, unas 30 veces por segundo)', 'each track\'s level / the mix\'s (K3, about 30 times a second)')],
])}</div></div>
<p>{t('<b>USB PULSE</b> ({0}): los golpes también salen como pulsos de audio por USB, en los canales 7–10 (uno por pista). Con esto encendido, las pistas por separado (STEMS) pasan a mono en los canales 3–6. Los canales 1–2 siempre son la mezcla.'.format(B['K4']), '<b>USB PULSE</b> ({0}): the hits also go out as audio pulses over USB, on channels 7–10 (one per track). With this on, the separate tracks (STEMS) go mono on channels 3–6. Channels 1–2 are always the mix.'.format(B['K4']))}</p>
<p class="note">{t('El jack TRS del FM-1 es solo entrada MIDI, así que el video sale por USB.', 'The FM-1\'s TRS jack is MIDI input only, so video goes out over USB.')}</p>
''')

    # ------------------------------------------------------------------ app
    sec('La app compañera', 'The companion app', f'''
<p>{t('<b>WarehousePlanet.exe</b> (Windows) y <b>WarehousePlanet.apk</b> (Android, por USB-OTG) hablan con el FM-1 por USB. Tienen el mismo motor de sonido que el firmware: lo que oyes en la app es lo que hace el FM-1. Mientras el FM-1 toca (PLAY o una toma), no acepta escrituras.',
'<b>WarehousePlanet.exe</b> (Windows) and <b>WarehousePlanet.apk</b> (Android, over USB-OTG) talk to the FM-1 over USB. They carry the same sound engine as the firmware: what you hear in the app is what the FM-1 makes. While the FM-1 plays (PLAY or a take), it refuses writes.')}</p>
{shot('app/t1-tracks.png', 'TRACKS: las cuatro pistas con su criatura y su tag; grupo, dados, mutar, nivel, paneo, estilo.', 'TRACKS: the four tracks with their creature and tag; group, dice, mutate, level, pan, style.', 'wide')}
{shot('app/t2-patch.png', 'PATCH: el circuito con cables reales. Arrastra de una salida a una entrada; toca un cable para cortarlo. Los 98 objetos (los de Pd vanilla en rosa), HOLD THIS BOX, tipo y fórmula. OPEN .PD/.SCD importa un patch de Pure Data o código de SuperCollider; PASTE SC, el código copiado.', 'PATCH: the circuit with real cables. Drag from an outlet to an inlet; tap a cable to cut it. The 98 objects (Pd vanilla\'s in pink), HOLD THIS BOX, kind and formula. OPEN .PD/.SCD imports a Pure Data patch or SuperCollider code; PASTE SC, the code you copied.', 'wide')}
''')
    sec('La app: más páginas', 'The app: more pages', f'''
{table([t('Página', 'Page'), t('Qué hace', 'What it does')], [
 ['FM-1', t('Conectar, ver los archivos del FM-1, respaldo de todo.', 'Connect, see the FM-1\'s files, back up everything.')],
 ['RECIPES', t('Qué prefieren los dados en cada grupo: 20 fuentes y SC, 9 efectos, 7 probabilidades. Se manda al FM-1 y sus dados obedecen.', 'What the dice favour in each group: 20 sources and SC, 9 effects, 7 chances. Sent to the FM-1 and its dice obey.')],
 ['BANKS', t('Los 4 bancos de 8 sonidos: traer, mandar, guardar en archivo.', 'The 4 banks of 8 sounds: get, send, save to a file.')],
 ['SONGS', t('Las 8 canciones: traer, guardar en la biblioteca, mandar.', 'The 8 songs: get, keep in the library, send.')],
 ['SAMPLES', t('Importar un WAV a una ranura de sample (o volverlo BREAK de 16 cortes).', 'Import a WAV into a sample slot (or make it a 16-slice BREAK).')],
 ['MASCOTS', t('Editar las mascotas de las pistas y mandarlas.', 'Edit the tracks\' mascots and send them.')],
])}
<div class="two">{shot('app/t3-recipes.png', 'RECIPES.', 'RECIPES.')}{shot('app/t6-banks.png', 'BANKS: cada sonido, su criatura y su tag.', 'BANKS: each sound, its creature and its tag.')}</div>
<p>{t('<b>Importar Pure Data</b>: OPEN .PD (o soltar el archivo en la ventana) convierte el lienzo de arriba de un patch en el PATCH de la pista. Los números de creación se vuelven perillas, <code>[r note] [r gate] [r vel] [r k1..k4]</code> son la voz, y lo que no existe en el FM-1 se nombra en la barra de estado.',
'<b>Importing Pure Data</b>: OPEN .PD (or dropping the file on the window) turns a patch\'s top canvas into the track\'s PATCH. Creation numbers become knobs, <code>[r note] [r gate] [r vel] [r k1..k4]</code> are the voice, and whatever the FM-1 lacks is named in the status line.')}</p>
''')

    # ------------------------------------------------------------------ quick card
    sec('Tarjeta rápida', 'Quick card', f'''
{table([t('Quiero…', 'I want to…'), t('Hago…', 'I do…')], [
 [t('un sonido nuevo', 'a new sound'), f"{B['EDIT']} → {B['PRESET']} →"],
 [t('volver al de antes', 'go back to the one before'), f"{B['PRESET']} ←"],
 [t('variarlo un poco', 'change it a little'), f"{B['ALGO']} →"],
 [t('doblarlo', 'bend it'), f"{B['K1']}–{B['K4']}"],
 [t('criar hijos', 'breed children'), f"{B['ARP']}, {B['SELECT']}, {B['ARP']}"],
 [t('una variante en cada tecla', 'a variant on every key'), f"{B['HOME']}, {B['ALGO']} → EXPERIMENTAL"],
 [t('cambiar una caja a mano', 'change a box by hand'), f"{B['ENV']}, {B['SELECT']}, {B['ALGO']}, {B['K1']}–{B['K4']}"],
 [t('guardarlo', 'keep it'), f"{B['SAVE']}, {B['SAVE']}"],
 [t('que toque sola', 'make it play by itself'), B['PLAY']],
 [t('grabar lo que toco', 'record what I play'), f"{B['PLAY']}, {B['REC']}"],
 [t('volverlo sample', 'make it a sample'), f"{B['REC']} ({t('detenido', 'stopped')}) / {B['LFO']}, {B['REC']}"],
 [t('un sonido granular de este', 'a granular sound from this one'), f"{B['LFO']}, {B['ALGO']} →"],
 [t('que se mueva distinto', 'make it move differently'), f"{B['LFO']}, {B['PRESET']} →"],
 [t('un LFO al tempo', 'an LFO on the tempo'), f"{B['LFO']}, {B['SELECT']}, {B['LFO']}"],
 [t('una melodía que suene bien', 'a melody that sounds right'), f"{B['HOME']}, {B['ALGO']} → MELODY, {B['PLAY']}"],
 [t('una canción', 'a song'), f"{B['SEQ']}, {B['PLAY']}"],
 [t('callar una pista', 'silence a track'), f"{B['HOME']} + {t('tecla blanca 1–4', 'white key 1–4')}"],
 [t('pulsos de video', 'video pulses'), f"{B['GLO']}, {B['SELECT']} → VIDEO, {B['K1']}"],
])}
<div class="art"><img src="art/cover.png" style="width:70%"></div>
''')
    return S


CSS = '''
@page { size: A4; margin: 14mm 14mm 16mm 14mm; }
* { box-sizing: border-box; }
body { font-family: Verdana, Geneva, sans-serif; font-size: 9.6pt; line-height: 1.42; color: #14121c; margin: 0; }
h1, h2 { font-family: "Arial Black", "Arial Bold", Arial, sans-serif; letter-spacing: .5px; }
.cover { height: 265mm; background: #ffe600; position: relative; padding: 16mm 12mm; page-break-after: always;
         border: 3mm solid #14121c; }
.cover .logo { width: 100%; }
.cover h1 { font-size: 30pt; margin: 4mm 0 0; color: #14121c; }
.cover .sub { font-size: 13pt; font-weight: bold; color: #e8268c; margin: 2mm 0 6mm; }
.cover .crowd { width: 100%; image-rendering: pixelated; margin-top: 4mm; }
.cover .foot { position: absolute; bottom: 10mm; left: 12mm; right: 12mm; font-size: 9pt; }
section { page-break-inside: auto; margin-bottom: 6mm; }
section.brk { page-break-before: always; }
h2 { font-size: 15pt; background: #1a3cc8; color: #ffe600; padding: 2.2mm 4mm; margin: 0 0 3mm;
     border-left: 4mm solid #e8268c; box-shadow: 1.2mm 1.2mm 0 #14121c; }
p { margin: 0 0 2.4mm; }
ul, ol { margin: 0 0 2.6mm 5mm; padding-left: 3mm; }
li { margin-bottom: 1mm; }
code { font-family: Consolas, "Courier New", monospace; font-size: 8.8pt; background: #efece2; padding: 0 1mm; }
pre { font-family: Consolas, "Courier New", monospace; font-size: 8.4pt; background: #efece2; padding: 2mm 3mm; white-space: pre-wrap; }
.k { display: inline-block; font-family: "Arial Black", Arial, sans-serif; font-size: 7.6pt; background: #14121c;
     color: #fff; padding: .2mm 1.6mm; border-radius: 1mm; box-shadow: .5mm .5mm 0 #e8268c; white-space: nowrap; }
table { border-collapse: collapse; width: 100%; margin: 1mm 0 3mm; font-size: 8.8pt; page-break-inside: avoid; }
th { background: #14121c; color: #ffe600; text-align: left; padding: 1.4mm 2mm; }
td { border-bottom: .3mm solid #c9c4b4; padding: 1.2mm 2mm; vertical-align: top; }
tr:nth-child(odd) td { background: #f7f4ea; }
figure { margin: 0 0 3mm; page-break-inside: avoid; }
figure.shot img { width: 72mm; image-rendering: pixelated; border: 1mm solid #14121c; box-shadow: 1.5mm 1.5mm 0 #1a3cc8; }
figure.small img { width: 46mm; }
.two > figure.small { flex: 0 0 48mm; }
figure.wide img { width: 100%; border: .8mm solid #14121c; }
figcaption { font-size: 8pt; color: #4a4658; margin-top: 1.6mm; max-width: 100%; }
.two { display: flex; gap: 6mm; align-items: flex-start; margin-bottom: 2mm; }
.two > div { flex: 1; }
.two > figure.shot { flex: 0 0 74mm; }
.note { background: #ffe600; border-left: 2mm solid #e8268c; padding: 2mm 3mm; font-size: 9pt; }
.art { text-align: center; margin: 2mm 0; }
.art img { width: 100%; image-rendering: pixelated; }
.toc { columns: 2; font-size: 8.8pt; margin-bottom: 4mm; }
.toc div { padding: .6mm 0; border-bottom: .3mm dotted #b8b2a0; }
'''

BREAK_BEFORE = {2, 3, 5, 6, 8, 10, 11, 12, 13, 15, 18, 19, 21}


def build(lang):
    global L
    L = lang
    S = sections()
    toc = ''.join(f'<div>{i + 1}. {html.escape(s[0])}</div>' for i, s in enumerate(S))
    body = ''
    for i, (title, content, cls) in enumerate(S):
        c = 'brk' if i in BREAK_BEFORE else ''
        body += f'<section class="{c}"><h2>{i + 1}. {html.escape(title)}</h2>{content}</section>\n'
    cover = f'''<div class="cover">
<img class="logo" src="../Art Base/WareHousePlanet_Title.png">
<h1>{t('Manual de uso', 'User\'s manual')}</h1>
<div class="sub">{t('Firmware para M-VAVE FM-1 · un juguete para inventar sonidos', 'Firmware for the M-VAVE FM-1 · a toy for inventing sounds')}</div>
<img class="crowd" src="art/cover.png">
<div class="foot">{t('Cada criatura de esta página es un sonido. Ninguno existía antes de que lo pidieras.', 'Every creature on this page is a sound. None of them existed before you asked for it.')}</div>
</div>'''
    first = f'<section><h2>{t("Contenido", "Contents")}</h2><div class="toc">{toc}</div></section>'
    doc = f'''<!DOCTYPE html><html lang="{lang}"><head><meta charset="utf-8">
<title>Warehouse Planet — {t("Manual", "Manual")}</title><style>{CSS}</style></head>
<body>{cover}{first}{body}</body></html>'''
    with open(os.path.join(HERE, f'manual_{lang}.html'), 'w', encoding='utf-8') as f:
        f.write(doc)


for lang in ('es', 'en'):
    build(lang)
print('manual_es.html manual_en.html')
