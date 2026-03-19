</$objtype/mkfile

BIN=/$objtype/bin/games
TARG=sms
OFILES=\
	z80.$O\
	mem.$O\
	sms.$O\
	vdp.$O\
	psg.$O\
	eui.$O\

HFILES=dat.h fns.h

</sys/src/cmd/mkone
#eui.$O: ../eui.c
#	$CC $CFLAGS ../eui.c
#z80.$O: ../md/z80.c
#	$CC $CFLAGS ../md/z80.c
