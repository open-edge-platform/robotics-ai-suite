#!/usr/bin/env python3
# Copyright (C) 2026 Intel Corporation
#
# SPDX-License-Identifier: Apache-2.0

"""
Embedded WebKit2GTK window for KVM Config Tool.
Same approach as ACRN Configurator (Tauri/WebKitGTK) — no external browser needed.
"""
import sys
import gi
gi.require_version('Gtk', '3.0')
try:
    gi.require_version('WebKit2', '4.1')
except ValueError:
    gi.require_version('WebKit2', '4.0')
from gi.repository import Gtk, WebKit2, GLib


class KVMConfigWindow(Gtk.Window):
    def __init__(self, url):
        super().__init__(title="KVM Config Tool")
        self.set_default_size(1400, 900)
        self.set_position(Gtk.WindowPosition.CENTER)

        webview = WebKit2.WebView()
        webview.load_uri(url)
        webview.connect('load-changed', self._on_load_changed)

        self.add(webview)
        self.connect('destroy', Gtk.main_quit)
        self.show_all()

    def _on_load_changed(self, webview, event):
        if event == WebKit2.LoadEvent.FINISHED:
            title = webview.get_title() or 'KVM Config Tool'
            self.set_title(title)


if __name__ == '__main__':
    url = sys.argv[1] if len(sys.argv) > 1 else 'http://localhost:4173'
    KVMConfigWindow(url)
    Gtk.main()
