# Copyright (c) Ry
# SPDX-License-Identifier: GPL-3.0-or-later
"""State-machine interface for the supported Thumby polysynth programs."""
import machine
import _tetra_poly

class PIO:
    OUT_LOW = 0
    SHIFT_LEFT = 0
    SHIFT_RIGHT = 1

_programs = ('pio_mixer', 'pio_wavegen', 'pio_lfsr')
_next_channel = 0

class _Program:
    def __init__(self, name):
        self.name = name

def asm_pio(*args, **kwargs):
    if args:
        raise NotImplementedError('unsupported PIO declaration')
    def decorate(function):
        name = function.__name__
        if name not in _programs or function.__globals__.get('__name__') != 'polysynth':
            raise NotImplementedError('unsupported PIO program')
        return _Program(name)
    return decorate

class StateMachine:
    def __init__(self, number, program, **kwargs):
        global _next_channel
        if not 0 <= number <= 7 or not isinstance(program, _Program) or program.name not in _programs:
            raise NotImplementedError('unsupported PIO state machine')
        program = program.name
        self._program = program
        self._active = False
        if program == 'pio_mixer':
            if number != 0:
                raise ValueError('invalid mixer state machine')
            _next_channel = 0
            self._channel = 0
            _tetra_poly.emit(1, 0, 0, 0)
        else:
            if number == 0 or _next_channel >= 7:
                raise ValueError('invalid synth channel')
            self._channel = _next_channel
            _next_channel += 1
            _tetra_poly.emit(2, self._channel, 1 if program == 'pio_lfsr' else 0, machine.freq() // 8)
            pin = kwargs.get('out_base')
            if pin is not None:
                _tetra_poly.bind(self._channel, pin)

    def active(self, value=None):
        if value is not None:
            self._active = bool(value)
            if not self._active:
                self.put(0)
        return int(self._active)

    def put(self, value, shift=0):
        if shift != 0:
            raise NotImplementedError('shifted PIO writes are unsupported')
        if value < 0 or value > 0xffffffff:
            raise ValueError('invalid PIO write')
        _tetra_poly.emit(4 if self._program == 'pio_mixer' else 3, self._channel, value, 0)

    def tx_fifo(self):
        # The supported synth checks for room before sending short command bursts.
        return 0
