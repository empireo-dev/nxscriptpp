/***********************************************************
Copyright 1994 by Lance Ellinghouse,
Cathedral City, California Republic, United States of America.

                        All Rights Reserved

Permission to use, copy, modify, and distribute this software and its 
documentation for any purpose and without fee is hereby granted, 
provided that the above copyright notice appear in all copies and that
both that copyright notice and this permission notice appear in 
supporting documentation, and that the name of Lance Ellinghouse
not be used in advertising or publicity pertaining to distribution 
of the software without specific, written prior permission.

LANCE ELLINGHOUSE DISCLAIMS ALL WARRANTIES WITH REGARD TO
THIS SOFTWARE, INCLUDING ALL IMPLIED WARRANTIES OF MERCHANTABILITY AND
FITNESS, IN NO EVENT SHALL LANCE ELLINGHOUSE BE LIABLE FOR ANY SPECIAL, 
INDIRECT OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES WHATSOEVER RESULTING 
FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN ACTION OF CONTRACT, 
NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF OR IN CONNECTION 
WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.

******************************************************************/

#ifndef NXSCRIPTPP_ROTOR_CORE_H
#define NXSCRIPTPP_ROTOR_CORE_H

#include <stddef.h>
#include <stdint.h>

enum { ROTOR_COUNT = 6, ROTOR_SIZE = 256 };

typedef struct {
    int32_t seed[3];
    int16_t key[5];
    int isinited;
    int size;
    int size_mask;
    int rotors;
    unsigned char e_rotor[ROTOR_COUNT * ROTOR_SIZE];
    unsigned char d_rotor[ROTOR_COUNT * ROTOR_SIZE];
    unsigned char positions[ROTOR_COUNT];
    unsigned char advances[ROTOR_COUNT];
    unsigned char initial_positions[ROTOR_COUNT];
} RotorState;

#ifdef __cplusplus
extern "C" {
#endif

void rotor_init(RotorState* state, const unsigned char* key, size_t key_size);
void rotor_encrypt(RotorState* state, unsigned char* data, size_t size);
void rotor_decrypt(RotorState* state, unsigned char* data, size_t size);

#ifdef __cplusplus
}
#endif
#endif
