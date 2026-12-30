// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#include "exceptions.hpp"
#include "devices/pl011.hpp"
#include "irq.hpp"
#include "klog.hpp"
#include "syscall.hpp"
#include "scheduler.hpp"

extern "C" char exception_vectors[];

MOMI_NAMESPACE_BEGIN

namespace Arch {

    void _put(const char* s) { kprint(s); }
    void _putc(char c)       { _kprint(&c, 1); }
    void _put_hex(u64 v) {
        char b[19] = "0x";
        for (u32 i = 0; i < 16; i++) b[2 + i] = "0123456789abcdef"[(v >> (60 - 4 * i)) & 0xF];
        kprint(b);
    }

    void install_vectors() {
        asm volatile("msr vbar_el1, %0\n\tisb" :: "r"(exception_vectors) : "memory");
    }

    namespace {
        // switches, not pointer tables: a table in .rodata holds link-time
        // (high) addresses, which aren't mapped yet if we fault before the MMU
        const char* source_name(u64 k) {
            switch (k & 3) { case 0: return "EL1t"; case 1: return "EL1h";
                             case 2: return "EL0/64"; default: return "EL0/32"; }
        }
        const char* type_name(u64 k) {
            switch (k & 3) { case 0: return "Sync"; case 1: return "IRQ";
                             case 2: return "FIQ"; default: return "SError"; }
        }

        const char* ec_name(u64 ec) {
            switch (ec) {
                case 0x00: return "unknown";
                case 0x01: return "WFI/WFE";
                case 0x07: return "FP/SIMD access";
                case 0x0E: return "illegal execution state";
                case 0x15: return "SVC";
                case 0x18: return "MSR/MRS trap";
                case 0x20: return "instruction abort (lower EL)";
                case 0x21: return "instruction abort";
                case 0x22: return "PC alignment";
                case 0x24: return "data abort (lower EL)";
                case 0x25: return "data abort";
                case 0x26: return "SP alignment";
                case 0x2F: return "SError";
                case 0x3C: return "BRK";
                default:   return "?";
            }
        }

        void put_reg(const char* name, u64 v) {
            _put(name); _put_hex(v); _putc('\n');
        }
    }

    [[noreturn]] void panic_frame(const TrapFrame* f) {
        using namespace Driver::PL011;

        const u64 ec = (f->esr >> 26) & 0x3F;
        _put("\n*** exception: ");
        _put(type_name(f->kind)); _put(" from "); _put(source_name(f->kind >> 2));
        _put(" ("); _put(ec_name(ec)); _put(")\n");
        put_reg("ESR  ", f->esr);
        put_reg("FAR  ", f->far);
        put_reg("ELR  ", f->elr);
        put_reg("SPSR ", f->spsr);
        put_reg("LR   ", f->x[30]);
        put_reg("SP   ", reinterpret_cast<u64>(f) + sizeof(TrapFrame));
        for (u32 i = 0; i < 30; i += 2) {
            _put("x"); _putc('0' + i / 10); _putc('0' + i % 10); _put(" ");
            _put_hex(f->x[i]); _put("  x");
            _putc('0' + (i + 1) / 10); _putc('0' + (i + 1) % 10); _put(" ");
            _put_hex(f->x[i + 1]); _putc('\n');
        }
        for (;;) asm volatile("wfe");
    }
};

MOMI_NAMESPACE_END

// Called from vectors.S. Nothing is handled yet, so every exception is fatal.
extern "C" MoMi_Kernel::Arch::TrapFrame* exception_dispatch(u64 kind, MoMi_Kernel::Arch::TrapFrame* f) {
    if ((kind == 5 || kind == 9) && MoMi_Kernel::g_irq) {
        MoMi_Kernel::g_irq->handle();
        return MoMi_Kernel::yield(f);
    }

    if (kind == 8 && ((f->esr >> 26) & 0x3F) == 0x15) {
        MoMi_Kernel::syscall(f);
        return f;
    }

    MoMi_Kernel::Arch::panic_frame(f);
}
