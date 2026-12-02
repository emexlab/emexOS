/*
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * Copyright (C) 2026 emexlab
 *
 * This file is part of libhook.
 *
 * libhook is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Affero General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * libhook is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with libhook. If not, see <https://www.gnu.org/licenses/>.
 */

#include <libhook/table.h>

const emex64_opfunc_entry_t kE64OpfuncTable[kE64OpcodeMAX + 1] = {
    /* core operations */
    [kE64OpcodeHLT] = { .minargs = 0, .maxargs = 0, .argmask = 0b00000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeNOP] = { .minargs = 0, .maxargs = 0, .argmask = 0b00000000000000000000000000000000, .isa = 15 },

    /* data operations */
    [kE64OpcodeMOV] = { .minargs = 2, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeMOVZ] = { .minargs = 2, .maxargs = 2, .argmask = 0b11000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeSWP] = { .minargs = 2, .maxargs = 2, .argmask = 0b11000000000000000000000000000000, .isa = 15 },
    [kE64OpcodePUSH] = { .minargs = 1, .maxargs = EMEX64_MAX_ARGS, .argmask = 0b00000000000000000000000000000000, .isa = 15 },
    [kE64OpcodePOP] = { .minargs = 1, .maxargs = EMEX64_MAX_ARGS, .argmask = 0b11111111111111111111111111111111, .isa = 15 },
    [kE64OpcodeLDB] = { .minargs = 2, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeLDW] = { .minargs = 2, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeLDD] = { .minargs = 2, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeLDQ] = { .minargs = 2, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeSTB] = { .minargs = 2, .maxargs = 2, .argmask = 0b00000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeSTW] = { .minargs = 2, .maxargs = 2, .argmask = 0b00000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeSTD] = { .minargs = 2, .maxargs = 2, .argmask = 0b00000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeSTQ] = { .minargs = 2, .maxargs = 2, .argmask = 0b00000000000000000000000000000000, .isa = 15 },

    /* arithmetic operations */
    [kE64OpcodeADD] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeSUB] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeMUL] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeDIV] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeIDIV] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeMOD] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeNOT] = { .minargs = 1, .maxargs = EMEX64_MAX_ARGS, .argmask = 0b11111111111111111111111111111111, .isa = 15 },
    [kE64OpcodeNEG] = { .minargs = 1, .maxargs = EMEX64_MAX_ARGS, .argmask = 0b11111111111111111111111111111111, .isa = 15 },
    [kE64OpcodeAND] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeOR] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeXOR] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeSHR] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeSHL] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeSAR] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeROR] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeROL] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 15 },
    [kE64OpcodePDEP] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 15 },
    [kE64OpcodePEXT] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeBSWAPW] = { .minargs = 1, .maxargs = 1, .argmask = 0b10000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeBSWAPD] = { .minargs = 1, .maxargs = 1, .argmask = 0b10000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeBSWAPQ] = { .minargs = 1, .maxargs = 1, .argmask = 0b10000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeINC] = { .minargs = 1, .maxargs = EMEX64_MAX_ARGS, .argmask = 0b11111111111111111111111111111111, .isa = 15 },
    [kE64OpcodeDEC] = { .minargs = 1, .maxargs = EMEX64_MAX_ARGS, .argmask = 0b11111111111111111111111111111111, .isa = 15 },

    /* control flow operations */
    [kE64OpcodeB] = { .minargs = 1, .maxargs = 1, .argmask = 0b00000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeCMP] = { .minargs = 2, .maxargs = 2, .argmask = 0b00000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeBE] = { .minargs = 1, .maxargs = 1, .argmask = 0b00000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeBNE] = { .minargs = 1, .maxargs = 1, .argmask = 0b00000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeBLT] = { .minargs = 1, .maxargs = 1, .argmask = 0b00000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeBGT] = { .minargs = 1, .maxargs = 1, .argmask = 0b00000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeBLE] = { .minargs = 1, .maxargs = 1, .argmask = 0b00000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeBGE] = { .minargs = 1, .maxargs = 1, .argmask = 0b00000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeBZ] = { .minargs = 2, .maxargs = 2, .argmask = 0b00000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeBNZ] = { .minargs = 2, .maxargs = 2, .argmask = 0b00000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeBLW] = { .minargs = 1, .maxargs = EMEX64_MAX_ARGS, .argmask = 0b00000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeWRET] = { .minargs = 0, .maxargs = 0, .argmask = 0b00000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeIRET] = { .minargs = 0, .maxargs = 0, .argmask = 0b00000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeBL] = { .minargs = 1, .maxargs = 1, .argmask = 0b00000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeRET] = { .minargs = 0, .maxargs = 0, .argmask = 0b00000000000000000000000000000000, .isa = 15 },

    /* data operations v2 */
    [kE64OpcodeCLR] = { .minargs = 1, .maxargs = EMEX64_MAX_ARGS, .argmask = 0b11111111111111111111111111111111, .isa = 15 },
    [kE64OpcodeCMOV] = { .minargs = 2, .maxargs = 2, .argmask = 0b00000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeCMOVB] = { .minargs = 2, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeCLAR] = { .minargs = 0, .maxargs = 0, .argmask = 0b00000000000000000000000000000000, .isa = 15 },

    /* control flow operations v2 */
    [kE64OpcodeBBZ] = { .minargs = 3, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 15 },
    [kE64OpcodeBBNZ] = { .minargs = 3, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 15 },

    /* ISA v16 (data operations v3) */
    [kE64OpcodeRDRND] = { .minargs = 1, .maxargs = 1, .argmask = 0b10000000000000000000000000000000, .isa = 16 },
    [kE64OpcodeMOVM] = { .minargs = 3, .maxargs = 3, .argmask = 0b00000000000000000000000000000000, .isa = 16 },
    [kE64OpcodeCPYM] = { .minargs = 3, .maxargs = 3, .argmask = 0b00000000000000000000000000000000, .isa = 16 },
    [kE64OpcodeSETM] = { .minargs = 3, .maxargs = 3, .argmask = 0b00000000000000000000000000000000, .isa = 16 },

    /* ISA v16 (control flow operations v3) */
    [kE64OpcodeSVC] = { .minargs = 0, .maxargs = 0, .argmask = 0b00000000000000000000000000000000, .isa = 16 },

    /* ISA v17 (trap model and atomics) */
    [kE64OpcodeERET] = { .minargs = 0, .maxargs = 0, .argmask = 0b00000000000000000000000000000000, .isa = 17 },
    [kE64OpcodeCSWP] = { .minargs = 2, .maxargs = 2, .argmask = 0b01000000000000000000000000000000, .isa = 17 },
    [kE64OpcodeXCHG] = { .minargs = 2, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 17 },
    [kE64OpcodeCAS] = { .minargs = 3, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 17 },

    /* ISA v18 (floating point unit) */
    [kE64OpcodeFADD] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 18 },
    [kE64OpcodeFSUB] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 18 },
    [kE64OpcodeFMUL] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 18 },
    [kE64OpcodeFDIV] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 18 },
    [kE64OpcodeFMIN] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 18 },
    [kE64OpcodeFMAX] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 18 },
    [kE64OpcodeFSQRT] = { .minargs = 1, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 18 },
    [kE64OpcodeFMADD] = { .minargs = 4, .maxargs = 4, .argmask = 0b10000000000000000000000000000000, .isa = 18 },
    [kE64OpcodeFNEG] = { .minargs = 1, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 18 },
    [kE64OpcodeFABS] = { .minargs = 1, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 18 },
    [kE64OpcodeFCMP] = { .minargs = 2, .maxargs = 2, .argmask = 0b00000000000000000000000000000000, .isa = 18 },
    [kE64OpcodeFADDS] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 18 },
    [kE64OpcodeFSUBS] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 18 },
    [kE64OpcodeFMULS] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 18 },
    [kE64OpcodeFDIVS] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 18 },
    [kE64OpcodeFMINS] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 18 },
    [kE64OpcodeFMAXS] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 18 },
    [kE64OpcodeFSQRTS] = { .minargs = 1, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 18 },
    [kE64OpcodeFMADDS] = { .minargs = 4, .maxargs = 4, .argmask = 0b10000000000000000000000000000000, .isa = 18 },
    [kE64OpcodeFNEGS] = { .minargs = 1, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 18 },
    [kE64OpcodeFABSS] = { .minargs = 1, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 18 },
    [kE64OpcodeFCMPS] = { .minargs = 2, .maxargs = 2, .argmask = 0b00000000000000000000000000000000, .isa = 18 },
    [kE64OpcodeFCVTDS] = { .minargs = 2, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 18 },
    [kE64OpcodeFCVTSD] = { .minargs = 2, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 18 },
    [kE64OpcodeFCVTDI] = { .minargs = 2, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 18 },
    [kE64OpcodeFCVTDU] = { .minargs = 2, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 18 },
    [kE64OpcodeFCVTID] = { .minargs = 2, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 18 },
    [kE64OpcodeFCVTUD] = { .minargs = 2, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 18 },
    [kE64OpcodeFCVTSI] = { .minargs = 2, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 18 },
    [kE64OpcodeFCVTSU] = { .minargs = 2, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 18 },
    [kE64OpcodeFCVTIS] = { .minargs = 2, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 18 },
    [kE64OpcodeFCVTUS] = { .minargs = 2, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 18 },

    /* ISA v19 (efficiency additions) */
    [kE64OpcodeSEXT] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 19 },
    [kE64OpcodeCBLT] = { .minargs = 3, .maxargs = 3, .argmask = 0b00000000000000000000000000000000, .isa = 19 },
    [kE64OpcodeCLZ] = { .minargs = 1, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 19 },
    [kE64OpcodeCTZ] = { .minargs = 1, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 19 },
    [kE64OpcodePOPCNT] = { .minargs = 1, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 19 },
    [kE64OpcodeMULH] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 19 },
    [kE64OpcodeUMULH] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 19 },
    [kE64OpcodeADC] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 19 },
    [kE64OpcodeSBB] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 19 },

    /* ISA v19 (PAC extension) */
    [kE64OpcodePACIA] = { .minargs = 1, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 19 },
    [kE64OpcodeAUTIA] = { .minargs = 1, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 19 },
    [kE64OpcodePACDA] = { .minargs = 1, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 19 },
    [kE64OpcodeAUTDA] = { .minargs = 1, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 19 },
    [kE64OpcodeXPAC] = { .minargs = 1, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 19 },
    [kE64OpcodePACRET] = { .minargs = 0, .maxargs = 0, .argmask = 0b00000000000000000000000000000000, .isa = 19 },
    [kE64OpcodeRETA] = { .minargs = 0, .maxargs = 0, .argmask = 0b00000000000000000000000000000000, .isa = 19 },

    /* ISA v20 (performance update) */
    [kE64OpcodeRDTIME] = { .minargs = 1, .maxargs = 1, .argmask = 0b10000000000000000000000000000000, .isa = 20 },
    [kE64OpcodeWFE] = { .minargs = 0, .maxargs = 0, .argmask = 0b00000000000000000000000000000000, .isa = 20 },
    [kE64OpcodeSEV] = { .minargs = 0, .maxargs = 0, .argmask = 0b00000000000000000000000000000000, .isa = 20 },
    [kE64OpcodePAUSE] = { .minargs = 0, .maxargs = 0, .argmask = 0b00000000000000000000000000000000, .isa = 20 },
    [kE64OpcodeCBEQ] = { .minargs = 3, .maxargs = 3, .argmask = 0b00000000000000000000000000000000, .isa = 20 },
    [kE64OpcodeCBNE] = { .minargs = 3, .maxargs = 3, .argmask = 0b00000000000000000000000000000000, .isa = 20 },
    [kE64OpcodeCBGE] = { .minargs = 3, .maxargs = 3, .argmask = 0b00000000000000000000000000000000, .isa = 20 },
    [kE64OpcodeCBLTU] = { .minargs = 3, .maxargs = 3, .argmask = 0b00000000000000000000000000000000, .isa = 20 },
    [kE64OpcodeCBGEU] = { .minargs = 3, .maxargs = 3, .argmask = 0b00000000000000000000000000000000, .isa = 20 },
    [kE64OpcodeLDSB] = { .minargs = 2, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 20 },
    [kE64OpcodeLDSW] = { .minargs = 2, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 20 },
    [kE64OpcodeLDSD] = { .minargs = 2, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 20 },
    [kE64OpcodeLDADD] = { .minargs = 3, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 20 },
    [kE64OpcodeLDAND] = { .minargs = 3, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 20 },
    [kE64OpcodeLDOR] = { .minargs = 3, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 20 },
    [kE64OpcodeLDXOR] = { .minargs = 3, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 20 },
    [kE64OpcodeSWPADD] = { .minargs = 2, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 20 },
    [kE64OpcodeLDADDD] = { .minargs = 3, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 20 },
    [kE64OpcodeLDANDD] = { .minargs = 3, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 20 },
    [kE64OpcodeLDORD] = { .minargs = 3, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 20 },
    [kE64OpcodeLDXORD] = { .minargs = 3, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 20 },
    [kE64OpcodeSWPADDD] = { .minargs = 2, .maxargs = 2, .argmask = 0b10000000000000000000000000000000, .isa = 20 },
    [kE64OpcodeTLBI] = { .minargs = 0, .maxargs = 2, .argmask = 0b00000000000000000000000000000000, .isa = 20 },

    /* ISA v21 (32bit arithmetic update) */
    [kE64OpcodeADDD] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 21 },
    [kE64OpcodeIADDD] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 21 },
    [kE64OpcodeSUBD] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 21 },
    [kE64OpcodeISUBD] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 21 },
    [kE64OpcodeMULD] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 21 },
    [kE64OpcodeIMULD] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 21 },
    [kE64OpcodeSHLD] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 21 },
    [kE64OpcodeISHLD] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 21 },
    [kE64OpcodeSHRD] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 21 },
    [kE64OpcodeSARD] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 21 },
    [kE64OpcodeDIVD] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 21 },
    [kE64OpcodeIDIVD] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 21 },
    [kE64OpcodeMODD] = { .minargs = 2, .maxargs = 3, .argmask = 0b10000000000000000000000000000000, .isa = 21 },

    /* ISA v22 (calls that carry their arguments) */
    [kE64OpcodeBLA] = { .minargs = 1, .maxargs = 1 + EMEX64_CALL_ARGS, .argmask = 0b00000000000000000000000000000000, .isa = 22 },
};
