"""Builds the module's own firmware for the desktop: `engine.py ROOT OUT`.

lib/core_engine/prepare.py does it for the upstream Ectocore (the VCV Rack and
plug-in build). This adds the fork: its headers, the v0.3 BETA board, the real
lib/audio_restart.c, and a note of every read of the sample file (host_log). It
writes OUT/engine.c, which drive.c includes. No sets, no gap-free bank change."""
import re
import sys
from pathlib import Path

root=Path(sys.argv[1]).resolve(); out=Path(sys.argv[2]).resolve()
src=(root/'lib/core_engine/prepare.py').read_text()
def sub(a,b):
    global src
    assert src.count(a)==1,(a,src.count(a)); src=src.replace(a,b)
sub("'beatrepeat.h','button_change.h'","'beatrepeat.h','tripletrepeat.h','ott.h','break_bar.h','slice_mute.h','amen_turing.h','button_change.h'")
sub("'crossfade4_441.h','bitcrush.h'","'crossfade4_441.h','slice_fade.h','bitcrush.h'")
sub("'tapedelay.h','taptempo.h'","'tapedelay.h','output_limiter.h','taptempo.h'")
sub("'savefile.h','globals.h']","'savefile.h','clock_debug.h','globals.h','break_intensity.h','retrig_extreme.h','trig_out.h']")
sub("source+=expand('realtime_stretch.h')","source+=expand('realtime_stretch.h')+expand('break_tone.h')+expand('break_rhythm.h')+expand('groove.h')")
sub("source+=expand('audio_callback.h')","source+=expand('audio_profile.h')+expand('cpu_report.h')+(expand('jump_report.h') if (LIB/'jump_report.h').is_file() else '')+expand('audio_callback.h')")
sub("        array=typ.find('[')","        array=typ.find('[',typ.rfind('}')+1)")
sub("re.sub(r'\\b(static|extern)\\b','',prefix).strip()","re.sub(r'\\b(static|extern|volatile)\\b','',prefix).strip()+(re.match(r'\\w+\\s*((?:\\[[^\\]]*\\])*)',cpp[n['loc']['offset']:])[1])")
sub("'audio_restart.h': '#define AUDIO_RESTART_ENABLED 0\\n#define AUDIO_RESTART_WAKE_ENABLED 0\\n',","'audio_restart.h': read('audio_restart.h')+read('audio_restart.c').replace('#include \"audio_restart.h\"',''),")
sub("pre=['definitions.h',","pre=['definitions.h','audio_restart.h',")
host=(root/'lib/core_engine/host.h').read_text().replace('#define ECTOCORE_VERSION_4 1','#define ECTOCORE_VERSION_3 1\n#define GPIO_MODE_LEDA 12\n#define GPIO_MODE_LEDB 13\n#define LEDS_NO_GPIO 1')
host=host.replace('"../start_tempo.h"','"start_tempo.h"')
host+=Path(__file__).with_name('host_fork.h').read_text()
host=host.replace('#define AR_CALL(...)\n','')
host=host.replace('static int16_t audio_restart_fade(int16_t v,unsigned n) {return n<64?(int32_t)v*n/64:v;}','').replace('#define AUDIO_RESTART_FADE_FRAMES 64','')
out.mkdir(parents=True,exist_ok=True); inc=out/'inc'; inc.mkdir(exist_ok=True)
(inc/'host.h').write_text(host)
for n in ('media.inc','media_control.inc','api.inc'):
    t=(root/'lib/core_engine'/n).read_text()
    if n=='api.inc':
        a='beatrepeat=BeatRepeat_malloc();'
        assert t.count(a)==1
        t=t.replace(a,a+'tripletrepeat=TripletRepeat_malloc();ott=Ott_malloc();')
    (inc/n).write_text(t)
sub("'-I'+str(LIB/'core_engine')","'-I'+%r,'-I'+str(LIB/'core_engine')"%str(inc))
sub("ROOT = Path(__file__).resolve().parents[2]","ROOT = Path(%r)"%str(root))
g={'__name__':'prep','__file__':str(root/'lib/core_engine/prepare.py')}
exec(compile(src,'prepare.py','exec'),g)
g['prepare'](out)
t=(out/'firmware.c').read_text()
a='FRESULT read_result=zd_f_read(&fil_current,values,values_to_read,&fil_bytes_read,ZD_READ);'
assert t.count(a)==1
t=t.replace(a,'host_log(head,(int32_t)fil_current.offset,values_to_read_minus_peek,do_crossfade,phase_jumped,do_fade_in,do_fade_out,BeatRepeat_engaged(beatrepeat),phases[head]);\n'+a)
(out/'firmware.c').write_text(t)
g['generate'](out,'clang')
