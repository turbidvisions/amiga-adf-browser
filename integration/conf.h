/*
 * conf.h: replaces the selector's amiga/inc/conf.h for the modules built here.
 *
 * The selector keeps all 1000 slots in RAM (64000 bytes). This program only
 * ever changes slots 1 to 5, and the original save code writes whole 512-byte
 * sectors, so it needs just the slots that share their sector: 0 to 7.
 * With one drive per slot (checked by ff_bridge.c) the bytes written are the
 * same as with 1000. tests/run_tests.ps1 checks that against a 1000-slot build.
 */
#ifndef FF_INTEGRATION_CONF_H
#define FF_INTEGRATION_CONF_H
#ifndef MAX_NUMBER_OF_SLOT
#define MAX_NUMBER_OF_SLOT 8
#endif
#endif
