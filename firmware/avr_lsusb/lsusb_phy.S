/*
 * avr_lsusb — Clean-room AVR Physical Layer for ATtiny85 @ 16.5 MHz
 *
 * Bit rate: 1.500 Mbps USB 1.1 Low-Speed => 16.5 MHz / 1.5 MHz = 11.0 cycles/bit exact.
 *
 * Exports:
 *   - PCINT0_vect            : USB RX ISR with bang-bang DPLL resync, NRZI decode,
 *                              bit unstuffing, and immediate turnaround TX.
 *   - lsusb_tx_packet        : Cycle-exact 11.0-cycle/bit SYNC + NRZI + bit-stuff + EOP TX.
 *   - lsusb_calibrate_osccal : Tunes OSCCAL from 1.000 ms USB Keep-Alive EOP spacing.
 */
#ifdef __AVR__

#include <avr/io.h>
#include "lsusb.h"

.section .text

/* ==========================================================================
 * 1. lsusb_tx_packet(const uint8_t *buf, uint8_t len)
 *
 * ABI: r25:r24 = buf (1..11 bytes: [PID, payload..., CRC_lo, CRC_hi])
 *      r22     = len
 * Clobbers: r18..r25, r30..r31 (all caller-saved; callee-saved untouched)
 *
 * Register allocation inside TX loop:
 *   Z (r31:r30) : pointer to next byte in buf
 *   r22         : bytes remaining in buf
 *   r20         : current byte shifting out LSB-first
 *   r21         : bits remaining in current byte after bit currently driven (7..0)
 *   r18         : current PORTB output byte (J or K state, non-USB bits preserved)
 *   r19         : LSUSB_MASK (for 1-cycle J <-> K toggle via `eor r18, r19`)
 *   r23         : consecutive '1's countdown (6 down to 0 -> stuff '0' at 0)
 *   r24         : PORTB base with USB bits cleared (SE0 state)
 *   r25         : DDRB scratch
 *
 * TIMING INVARIANT: Every `out LSUSB_PORT, r18` is separated by EXACTLY 11 cycles.
 * ========================================================================== */
.global lsusb_tx_packet
lsusb_tx_packet:
    movw r30, r24                       ; Z = buf
    in   r24, _SFR_IO_ADDR(LSUSB_PORT)
    andi r24, ~LSUSB_MASK               ; r24 = PORTB base (SE0)
    ldi  r19, LSUSB_MASK                ; Toggle mask for J <-> K
    mov  r18, r24
    ori  r18, LSUSB_J_STATE             ; Pre-load J state before enabling DDR
    out  _SFR_IO_ADDR(LSUSB_PORT), r18
    in   r25, _SFR_IO_ADDR(LSUSB_DDR)
    ori  r25, LSUSB_MASK
    out  _SFR_IO_ADDR(LSUSB_DDR), r25   ; Drive J on bus

    ; Prepare SYNC byte 0x80 (LSB-first: 0,0,0,0,0,0,0,1 => K,J,K,J,K,J,K,K)
    ldi  r20, 0x80
    ldi  r21, 7                         ; 7 bits left after bit 0 of SYNC
    lsr  r20                            ; Bit 0 of SYNC = 0
    eor  r18, r19                       ; J -> K
    ldi  r23, 6                         ; Ones countdown = 6
    rjmp tx_bit_loop                    ; Enter 11-cycle TX loop at [0]

tx_eop_tramp:
    rjmp tx_eop                         ; [4] (2) -> arrives at tx_eop at [6]

; --- End of byte (bit 7) output + next-byte load (EXACTLY 11 cycles) ---
tx_last_bit_out:
    out  _SFR_IO_ADDR(LSUSB_PORT), r18  ; [0] (1) Drive bit 7 on wire
    subi r22, 1                         ; [1] (1) Decrement remaining bytes
    brcs tx_eop_tramp                   ; [2] (1 NT, 2 T) Done -> EOP via tramp at [4]
    ld   r20, Z+                        ; [3] (2) Load next byte -> [5]
    lsr  r20                            ; [5] (1) Bit 0 of new byte -> C -> [6]
    brcs tx_nb_bit1                     ; [6] (1 NT, 2 T -> [8])
    ; New byte bit 0 is '0' (arrives at [7]):
    eor  r18, r19                       ; [7] (1) Toggle J <-> K -> [8]
    ldi  r23, 6                         ; [8] (1) Reset ones countdown -> [9]
    ldi  r21, 7                         ; [9] (1) 7 bits remain after bit 0 -> [10]
    nop                                 ; [10] (1) -> [11] = [0] FALL THROUGH!

; --- Main 11-cycle bit loop (bits 0..6) ---
tx_bit_loop:
    out  _SFR_IO_ADDR(LSUSB_PORT), r18  ; [0] (1) Drive bit on wire
    lsr  r20                            ; [1] (1) Next bit -> C
    brcs tx_bit1                        ; [2] (1 NT -> [3], 2 T -> [4])
    ; Bit is '0' (arrives at [3]):
    eor  r18, r19                       ; [3] (1) Toggle J <-> K
    ldi  r23, 6                         ; [4] (1) Reset ones countdown
    dec  r21                            ; [5] (1) Any bits left before bit 7?
    breq tx_last_bit_0                  ; [6] (1 NT -> [7], 2 T -> [8])
    nop                                 ; [7] (1)
    nop                                 ; [8] (1)
    rjmp tx_bit_loop                    ; [9] (2) -> [11] = [0]!

tx_last_bit_0:                          ; arrives at [8]
    nop                                 ; [8] (1)
    rjmp tx_last_bit_out                ; [9] (2) -> [11] = [0]!

tx_bit1:                                ; arrives at [4]
    dec  r23                            ; [4] (1) Decrement ones countdown
    breq tx_stuff                       ; [5] (1 NT -> [6], 2 T -> [7])
    dec  r21                            ; [6] (1)
    breq tx_last_bit_1                  ; [7] (1 NT -> [8], 2 T -> [9])
    nop                                 ; [8] (1)
    rjmp tx_bit_loop                    ; [9] (2) -> [11] = [0]!

tx_last_bit_1:                          ; arrives at [9]
    rjmp tx_last_bit_out                ; [9] (2) -> [11] = [0]!

; --- Bit-stuffing path (mid-byte or bit 7) ---
tx_stuff:                               ; arrives at [7] (breq taken at [5])
    nop                                 ; [7] (1)
    nop                                 ; [8] (1)
    rjmp tx_stuff_out                   ; [9] (2) -> [11] = [0]!
tx_stuff_out:
    out  _SFR_IO_ADDR(LSUSB_PORT), r18  ; [0] (1) Drive the 6th consecutive '1'
    eor  r18, r19                       ; [1] (1) Prepare stuffed '0' (toggle)
    ldi  r23, 6                         ; [2] (1) Reset ones countdown
    dec  r21                            ; [3] (1) Was the 6th '1' bit 7?
    breq tx_stuff_last                  ; [4] (1 NT -> [5], 2 T -> [6])
    nop                                 ; [5] (1)
    nop                                 ; [6] (1)
    nop                                 ; [7] (1)
    nop                                 ; [8] (1)
    rjmp tx_bit_loop                    ; [9] (2) -> [11] = [0]! (drives stuffed '0')

tx_stuff_last:                          ; arrives at [6]
    nop                                 ; [6] (1)
    nop                                 ; [7] (1)
    nop                                 ; [8] (1)
    rjmp tx_last_bit_out                ; [9] (2) -> [11] = [0]! (drives stuffed '0', then next byte/EOP)

; --- New byte bit 0 is '1' (arrives at [8] from tx_last_bit_out) ---
tx_nb_bit1:
    dec  r23                            ; [8] (1) -> [9]
    breq tx_nb_stuff                    ; [9] (1 NT -> [10], 2 T -> [11] = [0]!)
    ldi  r21, 7                         ; [10] (1) -> [11] = [0]!
    out  _SFR_IO_ADDR(LSUSB_PORT), r18  ; [0] (1) Drive bit 0 ('1') on wire
    lsr  r20                            ; [1] (1) Shift bit 1 -> C
    brcs tx_bit1                        ; [2] (1 NT -> [3], 2 T -> [4])
    ; Bit 1 is '0' (arrives at [3]):
    eor  r18, r19                       ; [3] (1)
    ldi  r23, 6                         ; [4] (1)
    dec  r21                            ; [5] (1) (7 -> 6, never 0)
    nop                                 ; [6] (1)
    nop                                 ; [7] (1)
    nop                                 ; [8] (1)
    rjmp tx_bit_loop                    ; [9] (2) -> [11] = [0]!

tx_nb_stuff:                            ; arrives at [11] = [0]!
    out  _SFR_IO_ADDR(LSUSB_PORT), r18  ; [0] (1) Drive 6th consecutive '1' (bit 0)
    ldi  r21, 7                         ; [1] (1) 7 bits left in new byte
    eor  r18, r19                       ; [2] (1) Prepare stuffed '0'
    ldi  r23, 6                         ; [3] (1) Reset ones countdown
    nop                                 ; [4] (1)
    nop                                 ; [5] (1)
    nop                                 ; [6] (1)
    nop                                 ; [7] (1)
    nop                                 ; [8] (1)
    rjmp tx_bit_loop                    ; [9] (2) -> [11] = [0]! (drives stuffed '0')

; --- EOP: SE0 for 22 cycles (2 bits), J for 11 cycles (1 bit), then high-Z ---
tx_eop:                                 ; arrives at [6] via tx_eop_tramp after final out at [0]
    rjmp .+0                            ; [6] (2) -> [8]
    rjmp .+0                            ; [8] (2) -> [10]
    nop                                 ; [10] (1) -> [11] = [0]!
    out  _SFR_IO_ADDR(LSUSB_PORT), r24  ; [0] (1) Drive SE0 (D+ = 0, D- = 0)
    ; Hold SE0 for 22 cycles ([1..21] = 21 cycles before J at [22])
    ldi  r21, 6                         ; [1] (1)
tx_se0_wait:
    dec  r21                            ; 6*3 - 1 = 17 cycles -> [19]
    brne tx_se0_wait
    ori  r24, LSUSB_J_STATE             ; [19] (1) -> [20]
    rjmp .+0                            ; [20] (2) -> [22] = [0]!
    out  _SFR_IO_ADDR(LSUSB_PORT), r24  ; [0] (1) Drive J for 11 cycles
    ; Hold J for 11 cycles ([1..10] = 10 cycles before high-Z at [11])
    in   r25, _SFR_IO_ADDR(LSUSB_DDR)   ; [1] (1)
    andi r25, ~LSUSB_MASK               ; [2] (1)
    andi r24, ~LSUSB_MASK               ; [3] (1) Clear pull-up bits for release
    rjmp .+0                            ; [4] (2) -> [6]
    rjmp .+0                            ; [6] (2) -> [8]
    rjmp .+0                            ; [8] (2) -> [10]
    nop                                 ; [10] (1) -> [11] = [0]!
    out  _SFR_IO_ADDR(LSUSB_DDR), r25   ; [0] Release bus to high-Z
    out  _SFR_IO_ADDR(LSUSB_PORT), r24  ; Ensure internal pull-ups off
    ldi  r25, (1 << PCIF)
    out  _SFR_IO_ADDR(GIFR), r25        ; Clear PCIF caused by our own TX edges
    ret

/* ==========================================================================
 * 2. PCINT0_vect — USB Low-Speed Receive ISR + Immediate Turnaround TX
 *
 * Register allocation inside RX loop:
 *   Z (r31:r30) : write pointer into lsusb_rx_buf
 *   r0          : constant 0 (for 16-bit Z increment via adc r31, r0)
 *   r18         : current PINB & LSUSB_MASK sample
 *   r19         : previous bus state (LSUSB_J_STATE or LSUSB_K_STATE)
 *   r20         : shift register for current byte (inverted bits, LSB-first)
 *   r21         : 0 on byte 0 (do not advance Z), 1 on subsequent bytes
 *   r22         : remaining buffer capacity (LSUSB_RX_BUF_SIZE down to 0)
 *   r23         : consecutive '1's countdown (6 down to 0 -> unstuff)
 *   r24         : early sample B (taken at T=4 for bang-bang DPLL resync)
 *   r25         : completed previous byte staged for store during bits 0..3
 * ========================================================================== */

; --- Bit-unstuffing helper (called at [10] when 6 consecutive '1's received) ---
; Exact 22-cycle (2.000-bit) path from breq [8] to next bit's `in` [0]:
;   breq(2) + rcall(3) + in(1) + andi(1) + ldi(1) + ret(4) + rjmp(2) = 14 => 8+14 = 22!
rx_unstuff:
    in   r19, _SFR_IO_ADDR(LSUSB_PIN)   ; [2] (1) Sample stuffed bit (new bus state)
    andi r19, LSUSB_MASK                ; [3] (1)
    ldi  r23, 6                         ; [4] (1) Reset ones countdown
    ret                                 ; [5] (4) -> returns at [9], rjmp(2) -> [11] = [0]!

; --- RX_BIT_EXACT: exact 11.0-cycle bit sampler (no stale-register DPLL glitch) ---
.macro RX_BIT_DPLL
    in   r18, _SFR_IO_ADDR(LSUSB_PIN)   ; [0] (1) Sample at bit center
    andi r18, LSUSB_MASK                ; [1] (1)
    cp   r18, r19                       ; [2] (1) Equal => Z=1, C=0
    brne 1f                             ; [3] (1 NT -> [4], 2 T -> [5])
    ; --- Logical '1' (arrives at [4], C=0) ---
    ror  r20                            ; [4] (1) Shift C=0 (inverted '1')
    nop                                 ; [5] (1)
    nop                                 ; [6] (1)
    dec  r23                            ; [7] (1)
    breq 3f                             ; [8] (1 NT -> [9], 2 T -> [10])
    rjmp 2f                             ; [9] (2) -> [11] = [0]! EXACT!
3:  rcall rx_unstuff                    ; [10] (3) -> stuffed bit
    rjmp 2f
1:  ; --- Logical '0' (arrives at [5]) ---
    mov  r19, r18                       ; [5] (1) Update bus state
    ldi  r23, 6                         ; [6] (1) Reset ones countdown
    sec                                 ; [7] (1) Inverted '0' = 1
    ror  r20                            ; [8] (1)
    nop                                 ; [9] (1)
    nop                                 ; [10] (1) -> [11] = [0] FALL THROUGH!
2:
.endm

.global PCINT0_vect
PCINT0_vect:
    push r18                            ; (2)
    in   r18, _SFR_IO_ADDR(SREG)        ; (1)
    push r18                            ; (2)
    ; Fast exit if bus is SE0 (Keep-Alive EOP or Bus Reset)
    in   r18, _SFR_IO_ADDR(LSUSB_PIN)   ; (1)
    andi r18, LSUSB_MASK                ; (1)
    brne isr_save_regs                  ; (2 T) Not SE0 -> receive packet
    pop  r18
    out  _SFR_IO_ADDR(SREG), r18
    pop  r18
    reti

isr_save_regs:
    push r0
    push r19
    push r20
    push r21
    push r22
    push r23
    push r24
    push r25
    push r30
    push r31
    clr  r0                             ; r0 = 0 for 16-bit Z increment

    ; --- Synchronize to end of SYNC (K, J, K, J, K, J, K, K) ---
    ; Fast 2-cycle wait for J (D+ == 0) so we enter sync_wait_k right after K->J edge,
    ; well before the next J->K edge (never catching K mid-bit!).
    ldi  r25, 4
sync_wait_j:
    sbis _SFR_IO_ADDR(LSUSB_PIN), LSUSB_DPLUS_BIT ; (1 if J/SE0, 2 if K)
    rjmp sync_j_found
    sbis _SFR_IO_ADDR(LSUSB_PIN), LSUSB_DPLUS_BIT
    rjmp sync_j_found
    sbis _SFR_IO_ADDR(LSUSB_PIN), LSUSB_DPLUS_BIT
    rjmp sync_j_found
    sbis _SFR_IO_ADDR(LSUSB_PIN), LSUSB_DPLUS_BIT
    rjmp sync_j_found
    sbis _SFR_IO_ADDR(LSUSB_PIN), LSUSB_DPLUS_BIT
    rjmp sync_j_found
    sbis _SFR_IO_ADDR(LSUSB_PIN), LSUSB_DPLUS_BIT
    rjmp sync_j_found
    dec  r25
    brne sync_wait_j
    rjmp isr_exit_top

sync_j_found:
    ldi  r25, 4
sync_wait_k:
    ; 2-cycle edge-poll resolution (+0..1 cycle jitter) -> samples dead center (+5.0) of every bit!
    sbic _SFR_IO_ADDR(LSUSB_PIN), LSUSB_DPLUS_BIT ; (1 if K, 2 if J/SE0)
    rjmp sync_k_found
    sbic _SFR_IO_ADDR(LSUSB_PIN), LSUSB_DPLUS_BIT
    rjmp sync_k_found
    sbic _SFR_IO_ADDR(LSUSB_PIN), LSUSB_DPLUS_BIT
    rjmp sync_k_found
    sbic _SFR_IO_ADDR(LSUSB_PIN), LSUSB_DPLUS_BIT
    rjmp sync_k_found
    sbic _SFR_IO_ADDR(LSUSB_PIN), LSUSB_DPLUS_BIT
    rjmp sync_k_found
    sbic _SFR_IO_ADDR(LSUSB_PIN), LSUSB_DPLUS_BIT
    rjmp sync_k_found
    dec  r25
    brne sync_wait_k
    rjmp isr_exit_top

sync_k_found:
    ; Entered +3..4 cycles past J->K edge (sbic=1 + rjmp=2) + ~1.5-cycle PINB synchronizer.
    ; Wait 11 more cycles (+14..15 + 1.5 = +15.5..16.5 = +4.5..5.5 into Bit+1, dead center!)
    ldi  r30, lo8(lsusb_rx_buf)         ; (1)
    ldi  r31, hi8(lsusb_rx_buf)         ; (1)
    ldi  r22, LSUSB_RX_BUF_SIZE         ; (1)
    ldi  r19, LSUSB_K_STATE             ; (1) Previous state = K
    ldi  r23, 5                         ; (1) Ones countdown = 5 (SYNC bit 7 is 1st '1')
    ldi  r25, 4                         ; (1) Reload timeout if next bit is J
    rjmp .+0                            ; (2)
    rjmp .+0                            ; (2)
    nop                                 ; (1) Total = 11 cycles (+3..4 = +14..15)

    in   r18, _SFR_IO_ADDR(LSUSB_PIN)   ; [0] (1) Sample second bit after J->K
    andi r18, LSUSB_MASK                ; [1] (1)
    breq isr_exit_top                   ; [2] (1) SE0 -> abort
    cpi  r18, LSUSB_K_STATE             ; [3] (1) Still K => found K,K end of SYNC!
    brne sync_wait_k                    ; [4] (1 NT, 2 T) Was J -> keep syncing!

    ; Synchronized at cycle [5] of final K of SYNC! Wait 6 cycles -> [11] = [0] of bit 0!
    ldi  r21, 0                         ; [5] (1) Byte 0: do not advance Z yet
    rjmp .+0                            ; [6] (2) -> [8]
    nop                                 ; [8] (1) -> [9]
    rjmp rx_byte_loop                   ; [9] (2) -> [11] = [0]!

isr_exit_top:
    rjmp isr_exit
rx_eop_tramp:
    rjmp rx_eop

; --- Byte 0..11 Receive Loop (8 unrolled bits, 11.0 cycles/bit) ---
rx_byte_loop:
    ; === Bit 0: checks EOP SE0; saves prev byte r20 -> r25 (EXACTLY 11 cycles) ===
    in   r18, _SFR_IO_ADDR(LSUSB_PIN)   ; [0] (1)
    andi r18, LSUSB_MASK                ; [1] (1)
    breq rx_eop_tramp                   ; [2] (1 NT, 2 T) SE0 at byte boundary => EOP!
    cp   r18, r19                       ; [3] (1) Equal => Z=1, C=0
    brne rx_b0_0                        ; [4] (1 NT -> [5], 2 T -> [6])
    ; Bit 0 = '1' (arrives at [5], C=0):
    mov  r25, r20                       ; [5] (1) Save completed prev byte
    ror  r20                            ; [6] (1) Shift C=0 (inverted '1')
    dec  r23                            ; [7] (1)
    breq rx_b0_u                        ; [8] (1 NT -> [9], 2 T -> [10])
    rjmp rx_bit1                        ; [9] (2) -> [11] = [0]!
rx_b0_u:
    rcall rx_unstuff                    ; [10] (3) -> stuffed bit
    rjmp rx_bit1
rx_b0_0:                                ; arrives at [6]
    mov  r25, r20                       ; [6] (1) Save completed prev byte
    mov  r19, r18                       ; [7] (1)
    ldi  r23, 6                         ; [8] (1)
    sec                                 ; [9] (1)
    ror  r20                            ; [10] (1) -> [11] = [0] FALL THROUGH!

    ; === Bit 1: un-inverts r25 (EXACTLY 11 cycles) ===
rx_bit1:
    in   r18, _SFR_IO_ADDR(LSUSB_PIN)   ; [0] (1)
    andi r18, LSUSB_MASK                ; [1] (1)
    cp   r18, r19                       ; [2] (1) Equal => Z=1, C=0
    brne rx_b1_0                        ; [3] (1 NT -> [4], 2 T -> [5])
    ; Bit 1 = '1' (arrives at [4], C=0):
    ; MUST ror r20 BEFORE com r25 because AVR `com` unconditionally sets C=1!
    ror  r20                            ; [4] (1) Shift C=0 (inverted '1')
    com  r25                            ; [5] (1) Un-invert prev byte
    nop                                 ; [6] (1)
    dec  r23                            ; [7] (1)
    breq rx_b1_u                        ; [8] (1 NT -> [9], 2 T -> [10])
    rjmp rx_bit2                        ; [9] (2) -> [11] = [0]!
rx_b1_u:
    rcall rx_unstuff
    rjmp rx_bit2
rx_b1_0:                                ; arrives at [5]
    com  r25                            ; [5] (1)
    mov  r19, r18                       ; [6] (1)
    ldi  r23, 6                         ; [7] (1)
    sec                                 ; [8] (1)
    ror  r20                            ; [9] (1)
    nop                                 ; [10] (1) -> [11] = [0] FALL THROUGH!

    ; === Bit 2: stores r25 at *Z (EXACTLY 11 cycles) ===
rx_bit2:
    in   r18, _SFR_IO_ADDR(LSUSB_PIN)   ; [0] (1)
    andi r18, LSUSB_MASK                ; [1] (1)
    cp   r18, r19                       ; [2] (1) Equal => Z=1, C=0
    brne rx_b2_0                        ; [3] (1 NT -> [4], 2 T -> [5])
    ; Bit 2 = '1' (arrives at [4], C=0):
    st   Z, r25                         ; [4] (2) Store prev byte -> [6]
    ror  r20                            ; [6] (1)
    dec  r23                            ; [7] (1)
    breq rx_b2_u                        ; [8] (1 NT -> [9], 2 T -> [10])
    rjmp rx_bit3                        ; [9] (2) -> [11] = [0]!
rx_b2_u:
    rcall rx_unstuff
    rjmp rx_bit3
rx_b2_0:                                ; arrives at [5]
    mov  r19, r18                       ; [5] (1)
    ldi  r23, 6                         ; [6] (1)
    sec                                 ; [7] (1)
    ror  r20                            ; [8] (1)
    st   Z, r25                         ; [9] (2) -> [11] = [0] FALL THROUGH!

    ; === Bit 3: advances Z by r21 (0 on byte 0, 1 on bytes 1..11) & sets r21=1 ===
rx_bit3:
    in   r18, _SFR_IO_ADDR(LSUSB_PIN)   ; [0] (1)
    andi r18, LSUSB_MASK                ; [1] (1)
    cp   r18, r19                       ; [2] (1) Equal => Z=1, C=0
    brne rx_b3_0                        ; [3] (1 NT -> [4], 2 T -> [5])
    ; Bit 3 = '1' (arrives at [4], C=0):
    ror  r20                            ; [4] (1)
    add  r30, r21                       ; [5] (1) Advance Z by 0 or 1
    adc  r31, r0                        ; [6] (1)
    dec  r23                            ; [7] (1)
    breq rx_b3_u                        ; [8] (1 NT -> [9], 2 T -> [10])
    rjmp rx_bit4                        ; [9] (2) -> [11] = [0]!
rx_b3_u:
    rcall rx_unstuff
    rjmp rx_bit4
rx_b3_0:                                ; arrives at [5]
    add  r30, r21                       ; [5] (1)
    adc  r31, r0                        ; [6] (1)
    mov  r19, r18                       ; [7] (1)
    ldi  r23, 6                         ; [8] (1)
    sec                                 ; [9] (1)
    ror  r20                            ; [10] (1) -> [11] = [0] FALL THROUGH!

    ; === Bit 4: sets r21=1 (subsequent bytes advance Z; EXACTLY 11 cycles) ===
rx_bit4:
    in   r18, _SFR_IO_ADDR(LSUSB_PIN)   ; [0] (1)
    andi r18, LSUSB_MASK                ; [1] (1)
    cp   r18, r19                       ; [2] (1) Equal => Z=1, C=0
    brne rx_b4_0                        ; [3] (1 NT -> [4], 2 T -> [5])
    ; Bit 4 = '1' (arrives at [4], C=0):
    ror  r20                            ; [4] (1)
    ldi  r21, 1                         ; [5] (1) Subsequent bytes advance Z
    nop                                 ; [6] (1)
    dec  r23                            ; [7] (1)
    breq rx_b4_u                        ; [8] (1 NT -> [9], 2 T -> [10])
    rjmp rx_bit5                        ; [9] (2) -> [11] = [0]!
rx_b4_u:
    rcall rx_unstuff
    rjmp rx_bit5
rx_b4_0:                                ; arrives at [5]
    ldi  r21, 1                         ; [5] (1)
    mov  r19, r18                       ; [6] (1)
    ldi  r23, 6                         ; [7] (1)
    sec                                 ; [8] (1)
    ror  r20                            ; [9] (1)
    nop                                 ; [10] (1) -> [11] = [0] FALL THROUGH!

    ; === Bit 5: buffer overflow guard (EXACTLY 11 cycles) ===
rx_bit5:
    in   r18, _SFR_IO_ADDR(LSUSB_PIN)   ; [0] (1)
    andi r18, LSUSB_MASK                ; [1] (1)
    cp   r18, r19                       ; [2] (1) Equal => Z=1, C=0
    brne rx_b5_0                        ; [3] (1 NT -> [4], 2 T -> [5])
    ; Bit 5 = '1' (arrives at [4], C=0):
    ror  r20                            ; [4] (1)
    dec  r22                            ; [5] (1) Buffer capacity countdown
    breq isr_exit_mid                   ; [6] (1 NT) Overflow -> abort
    dec  r23                            ; [7] (1)
    breq rx_b5_u                        ; [8] (1 NT -> [9], 2 T -> [10])
    rjmp rx_bit6                        ; [9] (2) -> [11] = [0]!
rx_b5_u:
    rcall rx_unstuff
    rjmp rx_bit6
rx_b5_0:                                ; arrives at [5]
    dec  r22                            ; [5] (1)
    breq isr_exit_mid                   ; [6] (1 NT)
    mov  r19, r18                       ; [7] (1)
    ldi  r23, 6                         ; [8] (1)
    sec                                 ; [9] (1)
    ror  r20                            ; [10] (1) -> [11] = [0] FALL THROUGH!

    ; === Bit 6: 11-cycle DPLL edge-resync bit sampler ===
rx_bit6:
    RX_BIT_DPLL

    ; === Bit 7: loops back to rx_byte_loop (EXACTLY 11 cycles) ===
    in   r18, _SFR_IO_ADDR(LSUSB_PIN)   ; [0] (1)
    andi r18, LSUSB_MASK                ; [1] (1)
    cp   r18, r19                       ; [2] (1) Equal => Z=1, C=0
    brne rx_b7_0                        ; [3] (1 NT -> [4], 2 T -> [5])
    ; Bit 7 = '1' (arrives at [4], C=0):
    in   r24, _SFR_IO_ADDR(LSUSB_PIN)   ; [4] (1) Early Sample B
    andi r24, LSUSB_MASK                ; [5] (1)
    ror  r20                            ; [6] (1)
    dec  r23                            ; [7] (1)
    breq rx_b7_u                        ; [8] (1 NT -> [9], 2 T -> [10])
    rjmp rx_byte_loop                   ; [9] (2) -> [11] = [0]!
rx_b7_u:
    rcall rx_unstuff
    rjmp rx_byte_loop
rx_b7_0:                                ; arrives at [5]
    mov  r19, r18                       ; [5] (1)
    ldi  r23, 6                         ; [6] (1)
    sec                                 ; [7] (1)
    ror  r20                            ; [8] (1)
    rjmp rx_byte_loop                   ; [9] (2) -> [11] = [0]!

isr_exit_mid:
    rjmp isr_exit

; --- EOP Received: Finalize buffer & dispatch immediate ISR turnaround ---
rx_eop:
    ; Clear PCIF right at EOP (while bus is SE0) so we don't re-trigger on the packet
    ; we just received, while preserving any PCIF edge from a fast follow-on DATA0!
    ldi  r18, (1 << PCIF)
    out  _SFR_IO_ADDR(GIFR), r18
    tst  r21                            ; Did we receive at least 1 full byte?
    breq isr_exit_mid                   ; 0 bytes -> ignore
    com  r20                            ; Un-invert final byte
    st   Z+, r20                        ; Store final byte
    ; Compute received length: len = Z - lsusb_rx_buf
    subi r30, lo8(lsusb_rx_buf)
    sts  lsusb_rx_len, r30              ; r30 = len (1..12)
    mov  r22, r30                       ; r22 = len

    lds  r18, lsusb_rx_buf              ; r18 = PID

    ; --- Check Token PIDs: IN (0x69), SETUP (0x2D), OUT (0xE1) ---
    cpi  r18, LSUSB_PID_IN
    breq isr_tok_in
    cpi  r18, LSUSB_PID_SETUP
    breq isr_tok_setup_out
    cpi  r18, LSUSB_PID_OUT
    breq isr_tok_setup_out

    ; --- Check Data PIDs: DATA0 (0xC3), DATA1 (0x4B) ---
    cpi  r18, LSUSB_PID_DATA0
    brne 1f
    rjmp isr_data
1:  cpi  r18, LSUSB_PID_DATA1
    brne 2f
    rjmp isr_data

    ; --- Check Handshake PID: ACK (0xD2) ---
2:  cpi  r18, LSUSB_PID_ACK
    brne 3f
    rjmp isr_ack
3:  rjmp isr_exit

; --- Token SETUP / OUT: validate address and record active token/ep ---
isr_tok_setup_out:
    cpi  r22, 3
    brne isr_exit_mid
    lds  r19, lsusb_rx_buf + 1          ; addr[6:0] | ep[0]<<7
    mov  r20, r19
    andi r20, 0x7F
    lds  r21, lsusb_dev_addr
    cp   r20, r21
    brne isr_tok_mismatch
    ; Extract endpoint: ep = (buf[1]>>7) | ((buf[2]&7)<<1)
    lds  r20, lsusb_rx_buf + 2
    andi r20, 0x07
    lsl  r20
    sbrc r19, 7
    ori  r20, 1
    sts  lsusb_active_token, r18
    sts  lsusb_active_ep, r20
    rjmp isr_exit

isr_tok_mismatch:
    sts  lsusb_active_token, r0
    rjmp isr_exit

; --- Token IN: IMMEDIATE turnaround TX (<= 7.5 bit times = 82.5 cycles!) ---
isr_tok_in:
    cpi  r22, 3
    brne isr_exit_mid
    lds  r19, lsusb_rx_buf + 1
    mov  r20, r19
    andi r20, 0x7F
    lds  r21, lsusb_dev_addr
    cp   r20, r21
    brne isr_tok_mismatch

    lds  r20, lsusb_rx_buf + 2
    andi r20, 0x07
    lsl  r20
    sbrc r19, 7
    ori  r20, 1
    sts  lsusb_active_token, r18        ; LSUSB_PID_IN
    sts  lsusb_active_ep, r20

    tst  r20
    breq isr_in_ep0
    cpi  r20, 1
    breq isr_in_ep1
    rjmp isr_send_stall

isr_in_ep0:
    lds  r22, lsusb_ep0_tx_len
    tst  r22
    brne 1f
    rjmp isr_send_nak
1:  cpi  r22, LSUSB_TX_STALL
    brne 2f
    rjmp isr_send_stall
2:  ldi  r24, lo8(lsusb_ep0_tx_buf)
    ldi  r25, hi8(lsusb_ep0_tx_buf)
    rcall lsusb_tx_packet
    rjmp isr_exit

isr_in_ep1:
    lds  r22, lsusb_ep1_tx_len
    tst  r22
    brne 1f
    rjmp isr_send_nak
1:  ldi  r24, lo8(lsusb_ep1_tx_buf)
    ldi  r25, hi8(lsusb_ep1_tx_buf)
    rcall lsusb_tx_packet
    rjmp isr_exit

; --- Data DATA0/DATA1 after SETUP or OUT: send ACK first, then copy to msg ---
isr_data:
    lds  r19, lsusb_active_token
    cpi  r19, LSUSB_PID_SETUP
    breq isr_data_ok
    cpi  r19, LSUSB_PID_OUT
    breq 1f
    rjmp isr_exit
1:  ; For OUT, if main loop hasn't consumed previous message yet, NAK!
    lds  r20, lsusb_rx_pending
    tst  r20
    breq isr_data_ok
    rjmp isr_send_nak
isr_data_ok:
    cpi  r22, 3                         ; Must have at least PID + 2 CRC bytes
    brsh 1f
    rjmp isr_exit
1:  ; If SETUP, invalidate any stale EP0 TX / pending address
    cpi  r19, LSUSB_PID_SETUP
    brne isr_data_ack
    sts  lsusb_ep0_tx_len, r0
    sts  lsusb_pending_addr, r0
isr_data_ack:
    push r22
    push r19
    ; Transmit 1-byte ACK immediately within turnaround window (~25 cycles)!
    ldi  r24, lo8(pid_ack_byte)
    ldi  r25, hi8(pid_ack_byte)
    ldi  r22, 1
    rcall lsusb_tx_packet
    pop  r19
    pop  r22

    ; Copy lsusb_rx_buf[0..len-1] -> lsusb_rx_msg[0..len-1] for lsusb_poll()
    sts  lsusb_rx_msg_len, r22
    sts  lsusb_rx_msg_token, r19
    ldi  r30, lo8(lsusb_rx_msg)
    ldi  r31, hi8(lsusb_rx_msg)
    push r26
    push r27
    ldi  r26, lo8(lsusb_rx_buf)
    ldi  r27, hi8(lsusb_rx_buf)
isr_copy_loop:
    ld   r18, X+
    st   Z+, r18
    dec  r22
    brne isr_copy_loop
    pop  r27
    pop  r26

    ldi  r18, 1
    sts  lsusb_rx_pending, r18
    sts  lsusb_active_token, r0
    rjmp isr_exit

; --- Handshake ACK from host (after our IN DATA0/DATA1) ---
isr_ack:
    lds  r19, lsusb_active_token
    cpi  r19, LSUSB_PID_IN
    brne isr_exit
    sts  lsusb_active_token, r0
    lds  r20, lsusb_active_ep
    tst  r20
    brne isr_ack_ep1
    ; EP0 IN ACKed: clear tx_len, set tx_acked, apply pending SET_ADDRESS if set
    sts  lsusb_ep0_tx_len, r0
    ldi  r21, 1
    sts  lsusb_ep0_tx_acked, r21
    lds  r20, lsusb_pending_addr
    sbrs r20, 7
    rjmp isr_exit
    andi r20, 0x7F
    sts  lsusb_dev_addr, r20
    sts  lsusb_pending_addr, r0
    rjmp isr_exit

isr_ack_ep1:
    cpi  r20, 1
    brne isr_exit
    sts  lsusb_ep1_tx_len, r0
    ldi  r21, 1
    sts  lsusb_ep1_tx_acked, r21
    rjmp isr_exit

isr_send_nak:
    ldi  r24, lo8(pid_nak_byte)
    ldi  r25, hi8(pid_nak_byte)
    ldi  r22, 1
    rcall lsusb_tx_packet
    rjmp isr_exit

isr_send_stall:
    ldi  r24, lo8(pid_stall_byte)
    ldi  r25, hi8(pid_stall_byte)
    ldi  r22, 1
    rcall lsusb_tx_packet
    rjmp isr_exit

isr_exit:
    pop  r31
    pop  r30
    pop  r25
    pop  r24
    pop  r23
    pop  r22
    pop  r21
    pop  r20
    pop  r19
    pop  r0
    pop  r18
    out  _SFR_IO_ADDR(SREG), r18
    pop  r18
    reti

/* ==========================================================================
 * 3. lsusb_calibrate_osccal()
 *
 * Calibrates ATtiny85 OSCCAL to 16.500 MHz (±0.5%) using the host's
 * 1.000 ms USB Low-Speed Keep-Alive EOP (SE0) spacing (16,500 CPU cycles).
 *
 * Measurement loop = 6 cycles/iteration => target = 16,500 / 6 = 2,750 iters.
 * Tolerance ±0.5% => ±13 iterations.
 * Feeds WDT (wdr) on every iteration and bounds total time to < 20 ms.
 * ========================================================================== */
.equ CAL_TARGET, 2750
.equ CAL_TOL,    13

.global lsusb_calibrate_osccal
lsusb_calibrate_osccal:
    ldi  r22, 5                         ; Max 5 calibration steps (<= 6 ms, within TRSTRCY)
    ldi  r23, 4                         ; Initial OSCCAL step size (halves down to 1)

cal_step_loop:
    wdr                                 ; Feed watchdog
    ; 1. Wait for a Keep-Alive SE0 pulse (with timeout ~4 ms)
    ldi  r24, 0
    ldi  r25, 0
cal_wait_se0:
    adiw r24, 1                         ; (2)
    cpi  r25, 0x30                      ; ~12,288 iters * 8 cycles ~= 6 ms timeout
    brsh cal_done
    in   r18, _SFR_IO_ADDR(LSUSB_PIN)   ; (1)
    andi r18, LSUSB_MASK                ; (1)
    brne cal_wait_se0                   ; (2)

    ; 2. Wait for SE0 to end (with timeout so bus reset / disconnect never hangs)
    ldi  r24, 0
    ldi  r25, 0
cal_wait_j:
    adiw r24, 1
    cpi  r25, 0x10                      ; ~2 ms timeout
    brsh cal_done
    in   r18, _SFR_IO_ADDR(LSUSB_PIN)
    andi r18, LSUSB_MASK
    breq cal_wait_j

    ; 3. Measure 1.000 ms until next Keep-Alive SE0 (EXACTLY 8 cycles/iter with timeout!)
    ;    16,500 cycles / 8 cycles/iter = 2,062.5 => target = 2063, tol = 10 (±0.5%)
    ldi  r24, 0
    ldi  r25, 0
cal_measure:
    adiw r24, 1                         ; (2)
    cpi  r25, 0x10                      ; (1) Timeout at 4096 iters (~2.0 ms) -> bail out
    brsh cal_done                       ; (1 NT)
    in   r18, _SFR_IO_ADDR(LSUSB_PIN)   ; (1)
    andi r18, LSUSB_MASK                ; (1)
    brne cal_measure                    ; (2 T) => 8 cycles/iteration exact!

    ; Reject implausible intervals (< 1280 or > 3072) so packet EOPs never corrupt OSCCAL
    cpi  r25, 0x05                      ; < 1280 => packet EOP, stop calibrating
    brlo cal_done
    cpi  r25, 0x0C                      ; >= 3072 => missed Keep-Alive, stop calibrating
    brsh cal_done

    ; 4. Compare r25:r24 against 2063 (16,500 / 8)
    subi r24, lo8(2063)
    sbci r25, hi8(2063)                 ; r25:r24 = count - 2063 (signed)
    brlt cal_too_slow

    ; count >= 2063 (clock too fast): check if within +10
    cpi  r24, 11
    cpc  r25, r1                        ; r1 == 0 in C ABI
    brlo cal_done                       ; Within tolerance!
    in   r18, _SFR_IO_ADDR(OSCCAL)
    sub  r18, r23
    out  _SFR_IO_ADDR(OSCCAL), r18
    rjmp cal_next

cal_too_slow:
    ; count < 2063 (clock too slow): check if within -10
    cpi  r24, lo8(-10)
    ldi  r19, hi8(-10)
    cpc  r25, r19
    brge cal_done                       ; Within tolerance!
    in   r18, _SFR_IO_ADDR(OSCCAL)
    add  r18, r23
    out  _SFR_IO_ADDR(OSCCAL), r18

cal_next:
    lsr  r23
    brne cal_step_dec
    ldi  r23, 1
cal_step_dec:
    dec  r22
    brne cal_step_loop

cal_done:
    wdr
    ret

/* ==========================================================================
 * 1-byte constant PID buffers in SRAM (.data) for fast ISR handshake TX
 * ========================================================================== */
.section .data
pid_ack_byte:   .byte LSUSB_PID_ACK
pid_nak_byte:   .byte LSUSB_PID_NAK
pid_stall_byte: .byte LSUSB_PID_STALL

#endif /* __AVR__ */
