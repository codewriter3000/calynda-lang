#ifndef CALYNDA_ASM_EMIT_H
#define CALYNDA_ASM_EMIT_H

#include "machine.h"

#include <stdbool.h>
#include <stdio.h>
#include "diagnostic.h"

typedef CalyndaDiagnostic AsmEmitError;

bool asm_emit_program(FILE *out, const MachineProgram *program);
char *asm_emit_program_to_string(const MachineProgram *program);
bool asm_emit_get_error(const MachineProgram *program, AsmEmitError *out);
/*
 * Why the most recent emission failed, or NULL if it did not fail inside the
 * emitter. Emission never invents output for something it cannot encode; it
 * stops and records the reason here.
 */
const char *asm_emit_last_error(void);
bool asm_emit_format_error(const AsmEmitError *error,
                           char *buffer,
                           size_t buffer_size);

#endif /* CALYNDA_ASM_EMIT_H */
