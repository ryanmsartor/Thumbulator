# Copyright (c) Ry
# SPDX-License-Identifier: GPL-3.0-or-later

import json
import os
import ubinascii


def _mkdir(path):
    try:
        os.mkdir(path)
    except OSError:
        os.stat(path)


def _read(path):
    try:
        with open(path, 'r') as f:
            value = json.load(f)
        return value if isinstance(value, dict) else None
    except (OSError, ValueError):
        return None


class SavesClass:
    def __init__(self):
        self.savesPath = '/Saves'
        self.volatileDict = {}
        self._memory = {}

    def setName(self, subdir):
        if not isinstance(subdir, str) or not subdir or subdir in ('.', '..') or '/' in subdir or '\\' in subdir:
            raise ValueError('invalid save name')
        self.savesPath = '/Saves/' + subdir
        if not _storage_available:
            self.volatileDict = json.loads(self._memory.get(self.savesPath, '{}'))
            return
        _mkdir('/Saves')
        _mkdir(self.savesPath)
        self.volatileDict = _read(self.savesPath + '/persistent.json')
        if self.volatileDict is None:
            self.volatileDict = _read(self.savesPath + '/backup.json')
            if self.volatileDict is None:
                self.volatileDict = {}
            self.save()

    def setItem(self, key, value):
        if key[:3] == '__b':
            raise ValueError('save key uses reserved prefix')
        if isinstance(value, (bytes, bytearray)):
            self.volatileDict.pop(key, None)
            self.volatileDict['__b' + key] = ubinascii.b2a_base64(value).decode()
        else:
            self.volatileDict.pop('__b' + key, None)
            self.volatileDict[key] = value

    def getItem(self, key):
        value = self.volatileDict.get(key)
        if value is None:
            value = self.volatileDict.get('__b' + key)
            return None if value is None else ubinascii.a2b_base64(value)
        return value

    def delItem(self, key):
        value = self.volatileDict.pop(key, None)
        if value is None:
            value = self.volatileDict.pop('__b' + key, None)
            return None if value is None else ubinascii.a2b_base64(value)
        return value

    def hasItem(self, key):
        return key in self.volatileDict or '__b' + key in self.volatileDict

    def save(self, backup=False):
        if self.savesPath == '/Saves':
            # Keep entries assigned before a name was chosen.
            self.savesPath = '/Saves/temp'
        if not _storage_available:
            self._memory[self.savesPath] = json.dumps(self.volatileDict)
            return
        _mkdir('/Saves')
        _mkdir(self.savesPath)
        path = self.savesPath + '/persistent.json'
        temp = self.savesPath + '/persistent.tmp'
        with open(temp, 'w') as f:
            json.dump(self.volatileDict, f)
        if backup:
            try:
                _rename(path, self.savesPath + '/backup.json')
            except OSError as error:
                if error.args[0] != 2:
                    raise
        _rename(temp, path)

    def getName(self):
        return self.savesPath


saveData = SavesClass()
