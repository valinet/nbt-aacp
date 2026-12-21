"""Build the local NbtAndroidAuto plugin package (XML, manifest, text/image zips). Never installs anything.
Usage: python make_aa_entry_resources.py <output-dir>   (libNbtAndroidAuto.so is built separately in the QNX VM)
Text ids 2..9 are the status lines (50..56: the settings pages) the plugin switches between (aa_entry_plugin.cpp kTxt*);
the rows whose text is only in the XML (checkboxes, selection options) get theirs here, at build time (STATIC_FIRST)."""
from pathlib import Path
import shutil
import sys
import zipfile
import xml.etree.ElementTree as ET

source = Path(__file__).resolve().parent
output = Path(sys.argv[1]).resolve()
output.mkdir(parents=True, exist_ok=True)
ET.parse(source / 'NbtAndroidAuto.manifest')
shutil.copyfile(source / 'NbtAndroidAuto.manifest', output / 'NbtAndroidAuto.manifest')
# keep every line short: the page shows about 25 characters per line (car 2026-11-08)
GERMAN = {
    1: 'CarPlay / Android Auto',
    2: 'Telefon per USB verbinden',
    3: 'Kein Telefon verbunden',
    4: 'Wird gestartet ...',
    5: 'Geraet verbunden',   # session running (back since 2026-12-04, user; a space 2026-11-30 to 12-04)
    6: 'Telefon neu anstecken',
    7: 'Geraet nicht unterstuetzt',
    8: 'Dienst laeuft nicht',
    9: 'Nur das Telefon anstecken',
    10: 'Bildmodus',
    11: 'Split screen',
    12: 'Full width',
    13: 'Tipp: 16:9 + Split-Screen',
    14: 'Breitbild: etwas weicher',
    15: 'Wechsel: Telefon abziehen',
    16: 'Split screen (aktiv)',
    17: 'Full width (aktiv)',
    18: 'Bildmodus gespeichert',
    19: 'Dienst neu starten',
    20: 'Dienst startet neu',
    21: 'System neu starten',
    22: 'Head Unit jetzt neu starten?',
    23: 'Jetzt neu starten',
    24: 'Startet neu ...',
    25: 'Erst 30 s nach dem Start',
    26: 'Neustart laeuft bereits',
    27: 'Seite erneut oeffnen',
    28: 'Diagnoseserver nicht erreichbar',
    29: 'Neustart abgelehnt',
    30: 'Keine Antwort vom Diagnoseserver',
    31: 'Start at boot: on',
    32: 'Start at boot: off',
    33: 'Setting saved',
    34: 'Start at boot',
    35: 'Show widget at startup: on',
    36: 'Show widget at startup: off',
    37: 'Show widget at startup',
    38: 'Decoder: Software',
    39: 'Decoder: Hardware',
    40: 'Decoder',
    41: 'Widget size: Full width',
    42: 'Widget size: Small',
    43: 'Widget size: Trip only',
    44: 'Widget size: Car only',
    45: 'Widget size',
    46: 'Bitte System neu starten',
    50: 'Einstellungen',
    51: 'Erweitert',
    52: 'Zuruecksetzen',
    53: 'Alle Werte zuruecksetzen?',
    54: 'Ja',
    55: 'Nein',
    56: 'Neustart',
    57: 'Apple CarPlay',
    58: 'Android Auto',
    59: 'CarPlay / Android Auto hoeren',
    60: 'Apple CarPlay hoeren',
    61: 'Android Auto hoeren',
    62: 'Einstellungen',
    63: 'Einstellungen',
    67: 'OPTION druecken fuer',
    68: 'Einstellungen.',
    69: 'Einstellungen.',
    79: 'Einstellungen.',
    # Advanced (2026-12-06): the note, the selection rows (by the choice), the TEL and voice rows (by the phone), the
    # selection pages' titles (aa_entry_plugin.cpp kChoices, kTxtTel*, kTxtVoice*)
    80: '* gilt nach Erweitert > Neustart',
    81: 'Bei Verbindung oeffnen: Nie',
    82: 'Bei Verbindung oeffnen: Beim Start',
    83: 'Bei Verbindung oeffnen: Immer',
    93: 'Fahrerseite: Automatisch',
    94: 'Fahrerseite: Links',
    95: 'Fahrerseite: Rechts',
    102: 'Sprachtaste halten fuer Siri / Android-Assistent',
    105: 'Bei Verbindung oeffnen',
    107: 'Fahrerseite',
    108: 'Farbschema',
    # the main page, under the OPTION hint (user 2026-12-06): what a long BACK does there
    109: 'BACK halten: zurueck zum',
    110: 'vorherigen iDrive-Bildschirm.',
    # Advanced (2026-12-06): the row of the forwarded buttons and its page's title
    112: 'Tasten weiterleiten',
    # the trip box's side (2026-12-06): Advanced's row by the choice, its page's title and grey question
    140: 'Position des Trip / Fahrzeug-Overlays: Rechts',
    141: 'Position des Trip / Fahrzeug-Overlays: Links',
    142: 'Overlay-Position',
    143: 'Position des Trip / Fahrzeug-Overlays',
    192: 'Audioquelle *: F3 (Online Entertainment)',
    193: 'Audioquelle *: F6 (wie 2026.12.04)',
    194: 'Audioquelle',
    195: 'CarPlay / Android Auto als Quelle abspielen',
    196: 'Navigation',
    197: 'Kompatibilitaet',
    # the Settings topics split off Features (owner 2026-12-21)
    221: 'Drahtlos',
    222: 'Ton',
    223: 'Anzeige',
    224: 'Tasten',
    # where the phone map's speed limit shows (Navigation, 2026-12-15): the row by the choice (aa_entry_plugin.cpp
    # kChoices), its page's title and grey question
    198: 'Tempolimit der Handykarte: Aus',
    199: 'Tempolimit der Handykarte: Kombi und HUD',
    200: 'Tempolimit der Handykarte: Nur Kombi',
    201: 'Tempolimit der Handykarte: Nur HUD',
    202: 'Tempolimit',
    203: 'Tempolimit der Karte (kann abweichen)',
    # About (Settings, user 2026-12-06)
    144: 'Info',
    145: 'NBT AACP, CarPlay und Android Auto fuer BMW NBT',
    146: '\u00a9 2026 Valentin Radu. Alle Rechte vorbehalten.',
    147: 'https://github.com/valinet/nbt-android-auto',
    148: 'Freie Software, nur nicht-kommerzielle Nutzung.',
    150: 'Neu starten und Slot A verwenden',
    151: 'Neu starten und Slot B verwenden',
    152: 'Head Unit neu starten und Slot A verwenden?',
    153: 'Head Unit neu starten und Slot B verwenden?',
    # Logging (Advanced, page 56, user 2026-12-07): the row and title, the note on the * (the checkbox's text is in the XML)
    162: 'Protokollierung',
    163: '* Gilt nach einem Neustart',
    204: 'Koppelnavigation',
    205: 'Koppelnavigation neu anlernen',
    206: 'Koppelnavigation neu anlernen?',
    207: '6WA-HUD-Kopfzeile: Strassenname',
    208: '6WA-HUD-Kopfzeile: Ankunft + Entfernung',
    209: '6WA-HUD-Kopfzeile: Ankunft + Zeit',
    210: '6WA-HUD-Kopfzeile: Aus',
    211: 'HUD-Kopfzeile',
    212: 'Lautstaerkeanzeige: BMW',
    213: 'Lautstaerkeanzeige: Kompakt',
    214: 'Lautstaerkeanzeige: Aus',
    215: 'Lautstaerkeanzeige',
    216: 'Lautstaerkeaenderungen in CarPlay / Android Auto anzeigen',
    # Color scheme (Display, page 49): the row by the choice, four options since 2026-12-19 (96..98 until then;
    # aa_entry_plugin.cpp kChoices)
    217: 'Farbschema: Automatisch (Abblendlicht)',
    218: 'Farbschema: Automatisch (Standlicht) *',
    219: 'Farbschema: Tag',
    220: 'Farbschema: Nacht',
}
ENGLISH = {
    1: 'CarPlay / Android Auto',
    2: 'Connect phone via USB',
    3: 'No phone connected',
    4: 'Starting ...',
    5: 'Device connected',   # session running (back since 2026-12-04, user)
    6: 'Reconnect the phone',
    7: 'Unsupported device',
    8: 'Service not running',
    9: 'Connect only the phone',
    10: 'Picture mode',
    11: 'Split screen',
    12: 'Full width',
    13: 'Tip: 16:9 + split screen',
    14: 'Widescreen: a bit softer',
    15: 'To switch: unplug phone',
    16: 'Split screen (active)',
    17: 'Full width (active)',
    18: 'Picture mode saved',
    19: 'Restart service',
    20: 'Service restarting',
    21: 'Restart system',
    22: 'Reboot head unit now?',
    23: 'Restart now',
    24: 'Rebooting ...',
    25: 'Not yet: 30 s after boot',
    26: 'Restart already running',
    27: 'Open the page again',
    28: 'Diagnostic server not reachable',
    29: 'Reset refused by the unit',
    30: 'No answer from diagnostic server',
    31: 'Start at boot: on',
    32: 'Start at boot: off',
    33: 'Setting saved',
    34: 'Start at boot',
    35: 'Show widget at startup: on',
    36: 'Show widget at startup: off',
    37: 'Show widget at startup',
    38: 'Decoder: Software',
    39: 'Decoder: Hardware',
    40: 'Decoder',
    41: 'Widget size: Full width',
    42: 'Widget size: Small',
    43: 'Widget size: Trip only',
    44: 'Widget size: Car only',
    45: 'Widget size',
    46: 'Please restart the system',
    50: 'Settings',
    51: 'Advanced',
    52: 'Reset',
    53: 'Reset all values?',
    54: 'Yes',
    55: 'No',
    56: 'Reboot',
    57: 'Apple CarPlay',
    58: 'Android Auto',
    59: 'Listen to CarPlay / Android Auto',
    60: 'Listen to Apple CarPlay',
    61: 'Listen to Android Auto',
    62: 'Settings',
    63: 'Settings',
    67: 'Press OPTION for',
    68: 'Settings.',
    69: 'Settings.',
    79: 'Settings.',
    # Advanced (2026-12-06): see the German texts above
    80: '* applies after Advanced > Reboot',
    81: 'Open when connected: Never',
    82: 'Open when connected: At startup',
    83: 'Open when connected: Always',
    93: 'Driver side: Automatic',
    94: 'Driver side: Left',
    95: 'Driver side: Right',
    102: 'Hold voice button for Siri / Android assistant',
    105: 'Open when connected',
    107: 'Driver side',
    108: 'Color scheme',
    109: 'Hold BACK to go to',
    110: 'previous screen in iDrive.',
    112: 'Forward buttons',
    140: 'Trip / Vehicle overlay position: Right',
    141: 'Trip / Vehicle overlay position: Left',
    142: 'Overlay position',
    143: 'Trip / Vehicle overlay position',
    192: 'Audio source *: F3 (Online Entertainment)',
    193: 'Audio source *: F6 (as in 2026.12.04)',
    194: 'Audio source',
    195: 'Play CarPlay / Android Auto sound as source',
    196: 'Navigation',
    197: 'Compatibility',
    # the Settings topics split off Features (owner 2026-12-21)
    221: 'Wireless',
    222: 'Sound',
    223: 'Display',
    224: 'Buttons',
    198: 'Phone map speed limit: Off',
    199: 'Phone map speed limit: Cluster and HUD',
    200: 'Phone map speed limit: Cluster only',
    201: 'Phone map speed limit: HUD only',
    202: 'Speed limit',
    203: "Phone map speed limit (may differ from car)",
    # About (Settings, user 2026-12-06; 145..148 the user's words, 2026-12-07)
    144: 'About',
    145: 'NBT AACP, CarPlay and Android Auto for BMW NBT',
    146: '\u00a9 2026 Valentin Radu. All rights reserved.',
    147: 'https://github.com/valinet/nbt-android-auto',
    148: 'This is free software, non-commercial use only.',
    150: 'Reboot and use slot A',
    151: 'Reboot and use slot B',
    152: 'Reboot head unit and use slot A?',
    153: 'Reboot head unit and use slot B?',
    # Logging (Advanced, page 56, user 2026-12-07): the row and title, the note on the * (the checkbox's text is in the XML)
    162: 'Logging',
    163: '* Applies after a reboot',
    # Dead reckoning (Advanced, pages 61 and 62, user 2026-12-15)
    204: 'Dead reckoning',
    205: 'Reset dead reckoning learning',
    206: 'Reset dead reckoning learning?',
    # HUD top line (Navigation, page 63, live)
    207: '6WA HUD top line: Street name',
    208: '6WA HUD top line: ETA + distance',
    209: '6WA HUD top line: ETA + time',
    210: '6WA HUD top line: Off',
    211: 'HUD top line',
    212: 'Volume display: BMW',
    213: 'Volume display: Compact',
    214: 'Volume display: Off',
    215: 'Volume display',
    216: 'Show volume changes in CarPlay / Android Auto',
    # Color scheme (Display, page 49): see the German texts above
    217: 'Color scheme: Automatic (Low Beam)',
    218: 'Color scheme: Automatic (Parking Light) *',
    219: 'Color scheme: Day',
    220: 'Color scheme: Night',
}
# European Portuguese (pt-PT, 2026-12-21): by the English text, as the web page's lang/pt-PT/*.json, for ENGLISH's ids and
# the XML's rows alike; a text missing here (or changed in English) stays English. At most 45 characters, as the English.
PORTUGUESE = {
    'Connect phone via USB': 'Ligar telemóvel por USB',
    'No phone connected': 'Nenhum telemóvel ligado',
    'Starting ...': 'A iniciar ...',
    'Device connected': 'Dispositivo ligado',
    'Reconnect the phone': 'Volte a ligar o telemóvel',
    'Unsupported device': 'Dispositivo não suportado',
    'Service not running': 'Serviço não iniciado',
    'Connect only the phone': 'Ligue apenas o telemóvel',
    'Picture mode': 'Modo de imagem',
    'Tip: 16:9 + split screen': 'Dica: 16:9 + split screen',
    'Widescreen: a bit softer': 'Panorâmico: mais suave',
    'To switch: unplug phone': 'Trocar: desligue o telem.',
    'Split screen (active)': 'Split screen (ativo)',
    'Full width (active)': 'Full width (ativo)',
    'Picture mode saved': 'Modo de imagem guardado',
    'Restart service': 'Reiniciar serviço',
    'Service restarting': 'Serviço a reiniciar',
    'Restart system': 'Reiniciar sistema',
    'Reboot head unit now?': 'Reiniciar a unidade agora?',
    'Restart now': 'Reiniciar agora',
    'Rebooting ...': 'A reiniciar ...',
    'Not yet: 30 s after boot': 'Só 30 s após o arranque',
    'Restart already running': 'Reinício já em curso',
    'Open the page again': 'Abra a página de novo',
    'Diagnostic server not reachable': 'Servidor de diagnóstico inacessível',
    'Reset refused by the unit': 'Reposição recusada pela unidade',
    'No answer from diagnostic server': 'Sem resposta do servidor de diagnóstico',
    'Start at boot: on': 'Iniciar no arranque: ligado',
    'Start at boot: off': 'Iniciar no arranque: desligado',
    'Setting saved': 'Definição guardada',
    'Start at boot': 'Iniciar no arranque',
    'Show widget at startup: on': 'Widget no arranque: ligado',
    'Show widget at startup: off': 'Widget no arranque: desligado',
    'Show widget at startup': 'Mostrar widget no arranque',
    'Decoder: Software': 'Descodificador: Software',
    'Decoder: Hardware': 'Descodificador: Hardware',
    'Decoder': 'Descodificador',
    'Widget size: Full width': 'Tamanho do widget: Largura total',
    'Widget size: Small': 'Tamanho do widget: Pequeno',
    'Widget size: Trip only': 'Tamanho do widget: Só viagem',
    'Widget size: Car only': 'Tamanho do widget: Só veículo',
    'Widget size': 'Tamanho do widget',
    'Please restart the system': 'Reinicie o sistema',
    'Settings': 'Definições',
    'Advanced': 'Avançado',
    'Reset': 'Repor',
    'Reset all values?': 'Repor todos os valores?',
    'Yes': 'Sim',
    'No': 'Não',
    'Reboot': 'Reiniciar',
    'Listen to CarPlay / Android Auto': 'Ouvir CarPlay / Android Auto',
    'Listen to Apple CarPlay': 'Ouvir Apple CarPlay',
    'Listen to Android Auto': 'Ouvir Android Auto',
    'Press OPTION for': 'Prima OPTION para',
    'Settings.': 'Definições.',
    '* applies after Advanced > Reboot': '* aplica-se após Avançado > Reiniciar',
    'Open when connected: Never': 'Abrir ao ligar: Nunca',
    'Open when connected: At startup': 'Abrir ao ligar: No arranque',
    'Open when connected: Always': 'Abrir ao ligar: Sempre',
    'Driver side: Automatic': 'Lado do condutor: Automático',
    'Driver side: Left': 'Lado do condutor: Esquerda',
    'Driver side: Right': 'Lado do condutor: Direita',
    'Hold voice button for Siri / Android assistant': 'Botão de voz: Siri / assistente Android',
    'Open when connected': 'Abrir ao ligar',
    'Driver side': 'Lado do condutor',
    'Color scheme': 'Esquema de cores',
    'Hold BACK to go to': 'Manter BACK para ir ao',
    'previous screen in iDrive.': 'ecrã anterior do iDrive.',
    'Forward buttons': 'Reencaminhar botões',
    'Trip / Vehicle overlay position: Right': 'Posição do overlay Viagem / Veículo: Direita',
    'Trip / Vehicle overlay position: Left': 'Posição do overlay Viagem / Veículo: Esquerda',
    'Overlay position': 'Posição do overlay',
    'Trip / Vehicle overlay position': 'Posição do overlay Viagem / Veículo',
    'About': 'Acerca de',
    'NBT AACP, CarPlay and Android Auto for BMW NBT': 'NBT AACP, CarPlay e Android Auto para BMW NBT',
    '© 2026 Valentin Radu. All rights reserved.': '© 2026 Valentin Radu. Direitos reservados.',
    'This is free software, non-commercial use only.': 'Software livre, só para uso não comercial.',
    'Reboot and use slot A': 'Reiniciar e usar o slot A',
    'Reboot and use slot B': 'Reiniciar e usar o slot B',
    'Reboot head unit and use slot A?': 'Reiniciar a unidade e usar o slot A?',
    'Reboot head unit and use slot B?': 'Reiniciar a unidade e usar o slot B?',
    'Logging': 'Registo',
    '* Applies after a reboot': '* Aplica-se após reiniciar',
    'Audio source *: F3 (Online Entertainment)': 'Fonte de áudio *: F3 (Online Entertainment)',
    'Audio source *: F6 (as in 2026.12.04)': 'Fonte de áudio *: F6 (como em 2026.12.04)',
    'Audio source': 'Fonte de áudio',
    'Play CarPlay / Android Auto sound as source': 'Som do CarPlay / Android Auto como fonte',
    'Navigation': 'Navegação',
    'Compatibility': 'Compatibilidade',
    'Phone map speed limit: Off': 'Limite do mapa: Desligado',
    'Phone map speed limit: Cluster and HUD': 'Limite do mapa: Quadrante e HUD',
    'Phone map speed limit: Cluster only': 'Limite do mapa: Só quadrante',
    'Phone map speed limit: HUD only': 'Limite do mapa: Só HUD',
    'Speed limit': 'Limite de velocidade',
    'Phone map speed limit (may differ from car)': 'Limite do mapa do telemóvel (pode diferir)',
    'Dead reckoning': 'Navegação estimada',
    'Reset dead reckoning learning': 'Reaprender a navegação estimada',
    'Reset dead reckoning learning?': 'Reaprender a navegação estimada?',
    '6WA HUD top line: Street name': 'Linha superior HUD 6WA: Rua',
    '6WA HUD top line: ETA + distance': 'Linha superior HUD 6WA: Chegada + distância',
    '6WA HUD top line: ETA + time': 'Linha superior HUD 6WA: Chegada + tempo',
    '6WA HUD top line: Off': 'Linha superior HUD 6WA: Desligada',
    'HUD top line': 'Linha superior do HUD',
    'Volume display: BMW': 'Indicação do volume: BMW',
    'Volume display: Compact': 'Indicação do volume: Compacta',
    'Volume display: Off': 'Indicação do volume: Desligada',
    'Volume display': 'Indicação do volume',
    'Show volume changes in CarPlay / Android Auto': 'Mostrar o volume no CarPlay / Android Auto',
    'Color scheme: Automatic (Low Beam)': 'Cores: Automático (médios)',
    'Color scheme: Automatic (Parking Light) *': 'Cores: Automático (mínimos) *',
    'Color scheme: Day': 'Cores: Dia',
    'Color scheme: Night': 'Cores: Noite',
    'Wireless': 'Sem fios',
    'Sound': 'Som',
    'Display': 'Ecrã',
    'Buttons': 'Botões',
    'Connect automatically when plugged in': 'Ligar automaticamente ao conectar',
    'Resume playback when coming back': 'Retomar a reprodução ao regressar',
    'Hold BACK to open CarPlay / Android Auto': 'Manter BACK abre o CarPlay / Android Auto',
    'Show Trip / Vehicle overlay': 'Mostrar overlay Viagem / Veículo',
    'Enable web server': 'Ativar servidor web',
    'Show frame rate overlay': 'Mostrar imagens por segundo',
    "Hide the phone's picture (debug)": 'Ocultar a imagem do telemóvel (depuração)',
    'Navigation arrows in cluster / HUD': 'Setas de navegação no quadrante / HUD',
    'Waze arrows from the CarPlay picture': 'Setas do Waze a partir da imagem do CarPlay',
    "Own arrows instead of BMW's *": 'Setas próprias em vez das da BMW *',
    'Prefer street names to road numbers': 'Preferir nomes de ruas a números de estrada',
    '6WB: navigation in the HUD *': '6WB: navegação no HUD *',
    '6WA: alternative layout (some F10/F11/F15) *': '6WA: disposição alternativa (F10/F11/F15) *',
    '6WA: show lane arrows': '6WA: mostrar setas das faixas',
    '6WA: modern 3D HUD layout': '6WA: HUD moderno em 3D',
    "Car's GPS for the phone's maps *": 'GPS do carro para os mapas do telemóvel *',
    'Wireless CarPlay / Android Auto': 'CarPlay / Android Auto sem fios',
    "Use the head unit's own Wi-Fi": 'Usar o Wi-Fi da própria unidade',
    'Android Auto instead of CarPlay': 'Android Auto em vez de CarPlay',
    'Resume playback when connected': 'Retomar a reprodução ao ligar',
    'Restore audio source when disconnected': 'Repor a fonte de áudio ao desligar',
    'Mute music during navigation prompts': 'Silenciar a música nos avisos de navegação',
    'Large Trip / Vehicle overlay': 'Overlay Viagem / Veículo grande',
    'Rounded corners in CarPlay': 'Cantos arredondados no CarPlay',
    'Use the entire display width *': 'Usar toda a largura do ecrã *',
    'Hold voice button for Siri / Assistant': 'Manter botão de voz: Siri / Assistente',
    'Phone key shows Favourites first': 'Tecla do telefone mostra primeiro Favoritos',
    'BMW app icon opens favourite 8': 'Ícone da app BMW abre o favorito 8',
    '500 mA for iPhones that keep reconnecting': '500 mA para iPhones que voltam a ligar',
    'Enable MINI screen': 'Ativar ecrã MINI',
    'Decode picture in software *': 'Descodificar a imagem por software *',
    'Limit display rate to 30 FPS *': 'Limitar o ecrã a 30 FPS *',
    'Keep phone connected via Bluetooth *': 'Manter o telemóvel ligado por Bluetooth *',
    'Never': 'Nunca',
    'At startup': 'No arranque',
    'Always': 'Sempre',
    'Automatic': 'Automático',
    'Left': 'Esquerda',
    'Right': 'Direita',
    'Automatic (Low Beam)': 'Automático (médios)',
    'Automatic (Parking Light) *': 'Automático (mínimos) *',
    'Day': 'Dia',
    'Night': 'Noite',
    'Compact': 'Compacta',
    'Off': 'Desligado',
    'Cluster and HUD': 'Quadrante e HUD',
    'Cluster only': 'Só quadrante',
    'HUD only': 'Só HUD',
    'Street name': 'Rua',
    'ETA + distance': 'Chegada + distância',
    'ETA + time': 'Chegada + tempo',
    'F6 (as in 2026.12.04)': 'F6 (como em 2026.12.04)',
    'MEDIA opens current music app': 'MEDIA abre a app de música atual',
    'TEL opens Phone app (no phone in iDrive)': 'TEL abre a app Telefone (sem tel. no iDrive)',
    'NAV opens current navigation app': 'NAV abre a app de navegação atual',
    'Enable persistent logging *': 'Ativar registo persistente *',
}
# The forwarded buttons' row in Advanced (user 2026-12-06; renamed 2026-12-08): 113 + mask, mask 1 MEDIA, 2 TEL,
# 4 NAV (aa_entry_plugin.cpp kTxtRedirectFirst); its page's header on two grey lines, 121 and 122
# (from here on Portuguese by id, as German: the texts of ENGLISH's ids, those it lacks stay English)
PORTUGUESE_IDS = {k: PORTUGUESE.get(v, v) for k, v in ENGLISH.items()}
REDIRECT_FIRST = 113
for texts, row, none, question in (
        (ENGLISH, 'Forward buttons: %s', 'None',
         ('When connected, forward these buttons', 'to CarPlay / Android Auto:')),
        (GERMAN, 'Tasten weiterleiten: %s', 'Keine',
         ('Bei Verbindung diese Tasten an', 'CarPlay / Android Auto weiterleiten:')),
        (PORTUGUESE_IDS, 'Reencaminhar botões: %s', 'Nenhum',
         ('Ao ligar, reencaminhar estes botões', 'para o CarPlay / Android Auto:'))):
    for mask in range(8):
        keys = [name for bit, name in ((1, 'MEDIA'), (2, 'TEL'), (4, 'NAV')) if mask & bit]
        texts[REDIRECT_FIRST + mask] = row % (', '.join(keys) if keys else none)
    texts[121], texts[122] = question
# "Android Auto DPI" (Advanced, user 2026-12-08): the gauge's text by its value, 100 .. 200 in 10 DPI steps
# (aa_entry_plugin.cpp kDpi: DPI_FIRST + step)
DPI_FIRST = 164
for texts, row in ((ENGLISH, 'Android Auto DPI: %d'), (GERMAN, 'Android Auto DPI: %d'),
                   (PORTUGUESE_IDS, 'Android Auto DPI: %d')):
    for i in range(11):
        texts[DPI_FIRST + i] = row % (100 + 10 * i)
# "Audio gain" (Advanced, user 2026-12-08): the gauge's text by its value, -24 .. +24 dB in 3 dB steps
# (aa_entry_plugin.cpp kGain: GAIN_FIRST + step; 175 .. 191, 183 = 0 dB)
GAIN_FIRST = 175
for texts, prefix in ((ENGLISH, 'Audio gain'), (GERMAN, 'Lautstaerke'), (PORTUGUESE_IDS, 'Ganho de áudio')):
    for i in range(17):
        db = -24 + 3 * i
        texts[GAIN_FIRST + i] = '%s: %s dB' % (prefix, '0' if db == 0 else '%+d' % db)
# The status lines once more for the full-screen page (state 13, iDrive's TerminalUI type; user 2026-12-04): there an
# element of iDrive's covers the line's start, so these copies start with HOLD_PAD spaces. Ids HOLD_FIRST.. in the
# order of HOLD_STATUS; the plugin maps them the same way (aa_entry_plugin.cpp, kHoldPadFirst).
HOLD_PAD = 30   # 20 until 2026-12-04 (car: "Device connected" lost its "Devi")
HOLD_FIRST = 70
HOLD_STATUS = (2, 3, 4, 5, 6, 7, 8, 9, 46)
for texts in (GERMAN, ENGLISH, PORTUGUESE_IDS):
    for i, base in enumerate(HOLD_STATUS):
        texts[HOLD_FIRST + i] = ' ' * HOLD_PAD + texts[base].strip() if texts[base].strip() else texts[base]
    # the two lines under the status, where the settings are (user 2026-12-04): "Press OPTION for" (67), then
    # "Settings." (79; 68 / 69 kept as aliases); under them what a long BACK does (109 / 110, user 2026-12-06); padded alike
    for i in (67, 68, 69, 79, 109, 110):
        texts[i] = ' ' * HOLD_PAD + texts[i]
# The rows whose text is only in the XML: a checkbox's or a radiobutton's model is its tick (raBoolModel), so iDrive shows
# the XML's text in every language. Each such text gets a text id (ENGLISH's if it has the text, else a new one from
# STATIC_FIRST in the XML's order) and its row a textModel: a textIdModel of that id, its model id above the XML's highest
# (every id there is unique). Rows with a textModel, or whose model is a text id or the plugin's data, stay as they are.
# The package's XML is the source one with those added; the web page still reads its text=.
STATIC_FIRST = 1000
xml = (source / 'NbtAndroidAuto.xml').read_text(encoding='utf-8')
root = ET.fromstring(xml.encode('utf-8'))
kinds = {e.get('id'): e.tag for e in root.iter() if e.tag.endswith('Model')}
ids = {int(e.get('id')) for e in root.iter() if (e.get('id') or '').isdigit()}
textIds = {v: k for k, v in sorted(ENGLISH.items(), reverse=True)}
modelOf, models = {}, ''
for e in root.iter():
    text = e.get('text')
    if e.tag not in ('checkbox', 'radiobutton') or not (text or '').strip() or e.get('textModel') or \
            kinds.get(e.get('model')) != 'raBoolModel':
        continue
    if text not in textIds:
        textIds[text] = STATIC_FIRST + len([k for k in ENGLISH if k >= STATIC_FIRST])
        ENGLISH[textIds[text]] = text
        PORTUGUESE_IDS[textIds[text]] = PORTUGUESE.get(text, text)
    if text not in modelOf:
        modelOf[text] = max(ids) + 1
        ids.add(modelOf[text])
        models += '      <textIdModel id="%d" textId="%d" preinst="false"/>\n' % (modelOf[text], textIds[text])
    row = '<%s id="%s" ' % (e.tag, e.get('id'))
    assert xml.count(row) == 1, row
    at = xml.index(' text="', xml.index(row))
    xml = xml[:at] + ' textModel="%d"' % modelOf[text] + xml[at:]
xml = xml.replace('    </models>', models + '    </models>', 1)
ET.fromstring(xml.encode('utf-8'))
(output / 'NbtAndroidAuto.xml').write_text(xml, encoding='utf-8')
# HmiMain3D picks the file by iDrive's language (manifest TextDBFile, the file's first line); an id it lacks is English
languages = {'de': GERMAN, 'en-UK': {}, 'en-US': {}, 'es-US': {}, 'es-ES': {}, 'fr-FR': {}, 'fr-CA': {}, 'it': {},
             'pt': PORTUGUESE_IDS, 'ru': {}}
with zipfile.ZipFile(output / 'NbtAndroidAuto_ALL_Texts.zip', 'w', zipfile.ZIP_DEFLATED) as archive:
    for language, own in languages.items():
        texts = dict(ENGLISH)
        texts.update(own)
        body = '100000=' + language + '\n' + ''.join('%d=%s\n' % (k, v) for k, v in sorted(texts.items()))
        archive.writestr(language + '.txt', body)
with zipfile.ZipFile(output / 'NbtAndroidAuto_ALL_Images.zip', 'w'):
    pass
print('Local package resources created:', output)
