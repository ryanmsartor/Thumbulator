# Copyright (c) Ry
# SPDX-License-Identifier: GPL-3.0-or-later

import framebuf
import thumby


class SSD1306:
    def __init__(self, width, height, external_vcc=False):
        if width != 72 or height != 40:
            raise ValueError('only the 72x40 Thumby display is supported')
        self.width = width
        self.height = height
        self.pages = height // 8
        self.external_vcc = external_vcc
        self.buffer = bytearray(width * self.pages)
        self._framebuffer = framebuf.FrameBuffer(self.buffer, width, height, framebuf.MONO_VLSB)

    def show(self):
        if len(self.buffer) != 360:
            raise ValueError('invalid SSD1306 buffer size')
        panel = thumby.display.display
        panel.buffer[:] = self.buffer
        panel.shading[:] = bytes(360)
        panel.show()

    def contrast(self, value):
        if value < 0 or value > 255:
            raise ValueError('contrast must be between 0 and 255')
        thumby.display.brightness(value)

    def invert(self, value):
        thumby.display.display.invert(value)

    def poweroff(self):
        thumby.display.display.poweroff()

    def poweron(self):
        thumby.display.display.poweron()

    def fill(self, color):
        self._framebuffer.fill(color)

    def pixel(self, *args):
        return self._framebuffer.pixel(*args)

    def hline(self, *args):
        self._framebuffer.hline(*args)

    def vline(self, *args):
        self._framebuffer.vline(*args)

    def line(self, *args):
        self._framebuffer.line(*args)

    def rect(self, *args):
        self._framebuffer.rect(*args)

    def fill_rect(self, *args):
        self._framebuffer.fill_rect(*args)

    def blit(self, *args):
        self._framebuffer.blit(*args)

    def scroll(self, *args):
        self._framebuffer.scroll(*args)

    def text(self, *args):
        self._framebuffer.text(*args)


class SSD1306_SPI(SSD1306):
    def __init__(self, width, height, spi, dc, res, cs, external_vcc=False):
        SSD1306.__init__(self, width, height, external_vcc)
        self.spi, self.dc, self.res, self.cs = spi, dc, res, cs


class SSD1306_I2C(SSD1306):
    def __init__(self, width, height, i2c, res=None, addr=0x3c, external_vcc=False):
        SSD1306.__init__(self, width, height, external_vcc)
        self.i2c, self.res, self.addr = i2c, res, addr
