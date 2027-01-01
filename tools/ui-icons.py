# SPDX-License-Identifier: GPL-3.0-or-later
"""Dormer UI artwork on a 24-unit grid. | separates accent; ! marks solid paths."""
from pathlib import Path
import sys

# Individually drawn masters: Chisel, Ink, Block.
MASTERS = {'checkbox': ('M12 6H21M12 17H21|M2 6L5 9L9 3M2 17L5 20L9 14',
              'M12 6H21M12 17H21M2 6L5 9L9 3M2 17L5 20L9 14',
              '!M11 5H22V8H11ZM11 16H22V19H11Z|M2 6L5 9L9 3M2 17L5 20L9 14'),
 'document-new': ('M12 21H5V3H14L19 8V11 M14 3V8H19|M18 14V22M14 18H22',
                  'M11 21H6Q4 21 4 19V5Q4 3 6 3H14L19 8V11 M14 3V8H19 M18 14V22M14 18H22',
                  '!M4 3H13V10H20V12H12V21H4ZM15 3L20 8H15Z|M18 14V22M14 18H22'),
 'draw-freehand': ('M3 21L5 14L16 3H18L21 6V8L10 19Z M13 6L18 11|M5 14L10 19',
                   'M3 21L5 15L16 4Q18 2 20 4Q22 6 20 8L9 19Z M13 7L17 11M5 15L9 19',
                   '!M3 21L5 14L12 7L17 12L10 19ZM5 19L8 18L6 16Z|!M14 5L17 2L22 7L19 10Z'),
 'edit-undo': ('M4 9H16L21 14V18H12|M9 3L3 9L9 15',
               'M4 9H14C23 9 23 19 15 19H12M9 4L4 9L9 14',
               '!M8 7H13Q23 7 21 20Q19 12 12 12H8Z|!M2 9.5L10 2V17Z'),
 'notebook-classic': ('M6 3H19L21 5V18L18 21H5L3 19V6Z M8 3V21|M12 3V12L15 10L18 12V3',
                  'M7 3H18Q20 3 20 5V19Q20 21 18 21H7Q4 21 4 18V6Q4 3 7 3Z M8 3V21 M12 3V11L15 9L18 11V3',
                  '!M4 5L6 3H19L21 5V18L18 21H4ZM7 5V19H9V5Z|!M12 3H18V13L15 11L12 13Z'),
 'insert-image': ('M3 5H18L21 8V19H3Z M3 16L9 10L15 16L18 13L21 16|M14 9L15 8L16 9L15 10Z',
                  'M5 4H19Q21 4 21 6V18Q21 20 19 20H5Q3 20 3 18V6Q3 4 5 4Z M3 16L9 10L15 16L18 13L21 16M16 '
                  '9h.2',
                  '!M2 4H22V20H2ZM4 6V16L10 10L16 16L19 13L20 14V6Z|!M14 9A2 2 0 1 1 18 9A2 2 0 1 1 14 9'),
 'search': ('M3 7L7 3H13L17 7V13L13 17H7L3 13Z|M15 15L21 21',
            'M17 10A7 7 0 1 1 3 10A7 7 0 1 1 17 10 M15 15L21 21',
            '!M18 10A8 8 0 1 1 2 10A8 8 0 1 1 18 10M15 10A5 5 0 1 0 5 10A5 5 0 1 0 15 10|!M14 17L17 14L23 '
            '20L20 23Z'),
 'view-history': ('M3 9L8 3H16L21 8V16L16 21H8L4 17 M3 4V9H8|M12 7V12L16 14',
                  'M3 9A9 9 0 1 1 4 17M3 4V9H8M12 7V12L16 14',
                  '!M3 10A10 10 0 1 1 3 17L6 16A7 7 0 1 0 6 10ZM1 5L9 12H1Z|M12 8V12L16 14')}

PAGE = 'M4 21V3H14L20 9V21Z M14 3V9H20'
FOLDER = 'M2 19V5H9L12 8H22V19Z'
GRID = 'M3 4H21V20H3Z M3 10H21M10 4V20'
PLUS = 'M17 12V22M12 17H22'
CLOCK = 'M21 12A9 9 0 1 1 3 12A9 9 0 1 1 21 12Z'
CAL = 'M3 5H21V21H3ZM3 10H21M8 3V7M16 3V7'
LINK = ('M11.5 14.5A4.25 4.25 0 0 1 10.5 7.5L14.5 3.5A4.25 4.25 0 0 1 20.5 9.5L18 12'
        '|M12.5 9.5A4.25 4.25 0 0 1 13.5 16.5L9.5 20.5A4.25 4.25 0 0 1 3.5 14.5L6 12')
TRASH = 'M5 6L6 21H18L19 6M3 6H21M9 6V3H15V6|M10 10V17M14 10V17'
TAG = 'M3 3H12L22 13L13 22L3 12Z|M7 7H9V9H7Z'
COPY = 'M7 8H20V21H7ZM4 16V3H15'
PASTE = 'M8 5H4V21H20V5H16M8 3H16V8H8Z'
T = 'M4 8V4H20V8M12 4V20M8 20H16'
CROSS = 'M5 5L19 19M5 19L19 5'
SYNC = 'M3 10L9 4H20M16 1L20 4L16 8|M21 14L15 20H4M8 16L4 20L8 23'
PATHS = {
    # Compact page controls; independent of the ribbon's window icons.
    'page-search': 'M16 10A6.5 6.5 0 1 1 3 10A6.5 6.5 0 1 1 16 10M14.2 14.5L21 21',
    'page-expand': 'M4 20L20 4M4 13V20H11M13 4H20V11',
    'page-contract': 'M3 21L10 14M3 14H10V21M21 3L14 10M14 3V10H21',
    # A full-width cover with a centered cut-out label and separate tabs.
    'folder-notes': ('!M20 5H23V9H20Z M20 11H23V15H20Z M20 17H23V20H20Z'
                     '|!M4 1.5H18L18.5 2V22L18 22.5H4Q2 22.5 2 20.5V3.5Q2 1.5 4 1.5Z M6.5 6H14V9H6.5Z'),
    'notebook-spiral': 'M6 3H20V21H6Z M10 8H16M10 12H14|M3 7H7M3 12H7M3 17H7',
    'folder': FOLDER,
    'folder-new': 'M11 19H2V5H9L12 8H22V10|' + PLUS,
    'folder-open': 'M2 19V5H9L12 8H20|M2 19L6 11H22L18 19Z',
    'folder-pictures': FOLDER + '|M5 16L9 12L13 16L16 13L19 16',
    'folder-sync': FOLDER + '|M6 14L9 11H16M18 14L15 17H8',
    # section group icons (Group Icon… picker)
    'group-briefcase': 'M3 8H21V20H3Z M9 8V5H15V8|M3 13H21',
    'group-home': 'M3 11L12 3L21 11 M5 9V21H19V9|M10 21V15H14V21',
    'group-heart': 'M12 20L4 12Q1 8 4 5Q8 2 12 7Q16 2 20 5Q23 8 20 12Z',
    'group-book': 'M12 6Q8 3 3 4V19Q8 18 12 21Q16 18 21 19V4Q16 3 12 6Z|M12 6V21',
    'group-idea': 'M9 17V14Q5 12 5 8.5A7 7 0 0 1 19 8.5Q19 12 15 14V17Z|M9 20H15M10 22.5H14',
    'group-flag': 'M5 22V3|M5 4H19L16 8.5L19 13H5',
    'group-person': 'M4 21Q4 14 12 14Q20 14 20 21Z|M16 7A4 4 0 1 1 8 7A4 4 0 1 1 16 7',
    'group-school': 'M12 4L2 9L12 14L22 9Z|M6 11V16Q12 20 18 16V11M21 9.5V15',
    'group-code': 'M8 7L3 12L8 17M16 7L21 12L16 17|M14 4L10 20',
    'group-music': 'M9 18V5L20 3V16|M9 18A3 3 0 1 1 3 18A3 3 0 1 1 9 18M20 16A3 3 0 1 1 14 16A3 3 0 1 1 20 16',
    'group-travel': 'M22 3L2 11L9 13L11 21Z|M22 3L9 13',
    'group-money': 'M2 6H22V18H2Z|M15 12A3 3 0 1 1 9 12A3 3 0 1 1 15 12',
    'group-archive': 'M2 4H22V8H2Z M4 8V20H20V8|M9 12H15',
    'group-nature': 'M5 19Q4 6 20 4Q20 18 5 19Z|M5 19L13 11',
    'group-health': 'M9 3H15V9H21V15H15V21H9V15H3V9H9Z',
    'group-globe': 'M21 12A9 9 0 1 1 3 12A9 9 0 1 1 21 12Z|M3 12H21M12 3Q7 12 12 21Q17 12 12 3',
    'view-pim-notes': 'M3 3H17V21H3Z M17 6H21V12H17M17 13H20V18H17|M7 8H13M7 12H11',
    'note': 'M4 3H20V15L14 21H4Z M14 21V15H20|M8 8H16M8 12H12',
    'text-x-generic': PAGE + '|M8 13H16M8 17H14',
    'application-pdf': PAGE + '|M7 18L12 10L16 18L7 15',
    'document-import': 'M5 10V3H15L20 8V21H5V18|M2 14H13M10 11L13 14L10 17',
    'document-new-from-template': 'M11 21H4V3H20V10M4 9H20M10 9V18|' + PLUS,
    'document-save-as-template': 'M4 3H17L21 7V21H4ZM8 3V9H16V3|M8 21V13H17V21M12 13V21',
    'document-open-recent': 'M10 21H4V3H14L20 9H14V3|M22 16A6 6 0 1 1 10 16A6 6 0 1 1 22 16M16 13V16L19 18',
    'document-open-remote': 'M10 5H4V20H19V14|M10 14L21 3M13 3H21V11',
    'document-print-preview': 'M7 8V3H17V8M7 17H2V8H22V17H17|M7 13H17V21H7Z',
    'document-sync': SYNC,
    'tab-new': 'M10 19H2V5H10L13 9H22V11M2 9H13|' + PLUS,
    'bookmark-new': 'M12 17L5 21V3H18V10|' + PLUS,
    'dialog-close': CROSS, 'dialog-ok': 'M3 12L9 18L21 5',
    'list-add': 'M4 12H20M12 4V20', 'list-remove': 'M4 12H20',
    'go-jump': 'M3 19V13L7 9H21|M15 3L21 9L15 15',
    'go-top': 'M5 3H19|M5 15L12 8L19 15M12 8V21',
    'go-bottom': 'M5 21H19|M5 9L12 16L19 9M12 16V3',
    'go-up': 'M5 15L12 8L19 15', 'go-down': 'M5 9L12 16L19 9',
    'go-previous': 'M15 5L8 12L15 19', 'go-next': 'M9 5L16 12L9 19',
    'view-more-horizontal': '!M3.5 12a2 2 0 1 0 4 0a2 2 0 1 0 -4 0M10 12a2 2 0 1 0 4 0a2 2 0 1 0 -4 0M16.5 12a2 2 0 1 0 4 0a2 2 0 1 0 -4 0',
    'edit-copy': COPY, 'edit-duplicate': COPY + '|M10 14H17M13.5 11V17',
    'edit-paste': PASTE + '|M8 13H16M8 17H14', 'edit-paste-style': PASTE + '|M9 12H15M12 12V18',
    'edit-cut': 'M9 17A3 3 0 1 1 3 17A3 3 0 1 1 9 17M21 17A3 3 0 1 1 15 17A3 3 0 1 1 21 17|M8 15L19 3M16 15L5 3',
    'edit-delete': TRASH, 'edit-delete-remove': 'M2 12L9 5H22V19H9Z|M12 9L18 15M12 15L18 9',
    'edit-clear': 'M3 15L14 4L21 11L11 21H9Z|M8 10L15 17M10 21H21',
    'edit-clear-all': 'M19 3L12 10M9 8L16 15L10 21H2L4 13Z|M6 20L9 16M15 21H22',
    'edit-select-all': 'M3 8V3H8M16 3H21V8M21 16V21H16M8 21H3V16|M8 8H16V16H8Z',
    'edit-select-lasso': 'M7 17C-3 12 3 3 13 4C24 4 25 18 10 17|M10 17A2 2 0 1 1 6 17A2 2 0 1 1 10 17M9 19Q12 23 16 20',
    'draw-text': T,
    'edit-select-text': 'M4 3V17L8 13.5L10.5 19.5L12.5 18.5L10 12.5H15Z|M19 8V21M17 8H21M17 21H21',
    'draw-line': 'M5 19L19 5|!M2 17H7V22H2ZM17 2H22V7H17Z',
    'draw-arrow': 'M4 20L20 4|M11 4H20V13',
    'draw-arrow-double': 'M5 19L19 5|M11 4H20V13M13 20H4V11',
    'draw-rectangle': 'M3 6H21V18H3Z',
    'draw-ellipse': 'M21 12A9 7 0 1 1 3 12A9 7 0 1 1 21 12Z',
    'draw-triangle': 'M12 4L21 20H3Z',
    'draw-diamond': 'M12 2L21 12L12 22L3 12Z',
    'draw-shapes': 'M3 3H11V11H3Z M17 13L22 21H12Z|M21 7A4 4 0 1 1 13 7A4 4 0 1 1 21 7Z',
    'draw-highlight': 'M4 16L15 3L21 9L10 19Z|M3 21H15M8 12L14 17',
    'format-text-bold': 'M6 4H14L17 6V10L14 12H6ZM6 12H16L19 15V18L16 20H6Z M8 4V20',
    'format-text-italic': 'M10 4H20M4 20H14|M15 4L9 20',
    'format-text-underline': 'M5 3V12L9 16H15L19 12V3|M4 21H20',
    'format-text-strikethrough': 'M18 6L15 3H9L6 6V9L16 14L18 16V18L15 21H9L6 18|M2 12H22',
    'format-text-color': 'M5 16L11 3H13L19 16M8 11H16|!M3 19H21V22H3Z',
    'format-fill-color': 'M3 12L12 3L20 11L11 20ZM5 3L12 10|M5 12H18M20 15L18 20L20 22L22 20Z',
    'format-list-ordered': 'M10 6H21M10 17H21|M3 4L5 3V9M2 14H6V16L2 20H6',
    'format-list-unordered': 'M10 6H21M10 17H21|!M2 4H6V8H2ZM2 15H6V19H2Z',
    'format-indent-more': 'M3 4H21M12 9H21M12 15H21M3 20H21|M4 9L7 12L4 15',
    'format-indent-less': 'M3 4H21M12 9H21M12 15H21M3 20H21|M7 9L4 12L7 15',
    'insert-link': LINK, 'insert-table': GRID,
    'mail-attachment': 'M8 12L15 5C20 0 25 6 20 11L11 20C6 25 -2 17 4 11L12 3|M17 9L10 16Q6 18 8 12',
    'tag': TAG, 'tag-folder': FOLDER + '|M7 11H12L16 15L13 18L7 14Z',
    'starred-symbolic': 'M12 2L15 9L22 10L17 15L18 22L12 18L6 22L7 15L2 10L9 9Z',
    'tools-check-spelling': 'M2 15L7 3H9L14 15M4 11H12|M10 17L14 21L22 11',
    'languages': 'M2 6H14M8 3V6M4 9L12 16M12 6L9 12L3 17|M12 21L17 10L22 21M14 17H20',
    'preferences-desktop-font': 'M2 19L8 4L14 19M4 14H12|M15 12H21V19H16V16H21',
    'clock': CLOCK + '|M12 6V12L17 15', 'view-calendar': CAL + '|M8 14H9M15 14H16M8 17H9',
    'view-calendar-day': CAL + '|M10 14L13 13V18',
    'view-calendar-time-spent': 'M9 21H3V5H21V9M3 10H14M8 3V7M16 3V7|M22 16A6 6 0 1 1 10 16A6 6 0 1 1 22 16M16 13V16H19',
    'configure': 'M3 6H7M12 6H21M3 12H13M18 12H21M3 18H6M11 18H21|M7 4H12V8H7ZM13 10H18V14H13ZM6 16H11V20H6Z',
    'color-picker': 'M4 21L5 15L14 6L18 10L9 19ZM11 5L19 13|M15 7L19 3L21 5L17 9',
    'view-fullscreen': 'M3 9V3H9M15 3H21V9M21 15V21H15M9 21H3V15',
    'view-restore': 'M3 9H9V3M15 3V9H21M21 15H15V21M9 21V15H3',
    'draw-pen-tip': 'M7 3H17V9L19 13L12 21L5 13L7 9Z|M7 9H17M12 13V21',
    'window-pin': 'M8 3H16M10 3V9L6 14H18L14 9V3|M12 14V22',
    'view-split-left-right': 'M2 4H22V20H2Z|M9 4V20M14 4V20',
    'sidebar-collapse-left': 'M2 4H22V20H2ZM8 4V20|M17 8L13 12L17 16',
    'sidebar-expand-left': 'M2 4H22V20H2ZM8 4V20|M13 8L17 12L13 16',
    'view-sort-ascending': 'M11 5H14M11 12H18M11 19H22|M5 20V4M2 7L5 4L8 7',
    'view-sort-descending': 'M11 5H22M11 12H18M11 19H14|M5 4V20M2 17L5 20L8 17',
    'edit-table-select-row': 'M3 4H21V20H3ZM10 4V10M10 15V20|!M3 10H21V15H3Z',
    'edit-table-select-column': 'M3 4H21V20H3ZM3 10H9M15 10H21M3 15H9M15 15H21|!M9 4H15V20H9Z',
    'edit-table-header': 'M3 4H21V20H3ZM3 15H21M10 10V20|!M3 4H21V10H3Z',
    'edit-table-borders': 'M3 4H21V20H3ZM3 12H21M12 4V20|M2 22L22 2',
    'edit-table-fit': 'M3 4V20M21 4V20|M7 12H17M10 9L7 12L10 15M14 9L17 12L14 15',
    'edit-table-distribute': 'M3 4H21V20H3ZM9 4V20M15 4V20|M4.5 12H7.5M10.5 12H13.5M16.5 12H19.5',
    'zoom-in': 'M17 10A7 7 0 1 1 3 10A7 7 0 1 1 17 10M15 15L21 21|M7 10H13M10 7V13',
    'zoom-out': 'M17 10A7 7 0 1 1 3 10A7 7 0 1 1 17 10M15 15L21 21|M7 10H13',
    'zoom-original': 'M3 8L6 6V18M16 8L19 6V18|M12 9V10M12 14V15',
    'system-run': 'M2 4H22V20H2Z|M6 8L10 12L6 16M13 16H18',
    'merge': 'M4 21V17L12 9L20 17V21|M12 10V3M8 7L12 3L16 7',
    'object-rotate-left': 'M8 10H20V21H8Z|M16 6Q6 0 3 11M2 6L3 11L7 8',
    'games-config-background': 'M3 3H21V21H3Z|M9 3V21M15 3V21M3 9H21M3 15H21',
    'image-missing': 'M3 5H21V19H3Z|M8 8L16 16M8 16L16 8',
    'media-playback-start': '!M7 4L20 12L7 20Z',
    'media-playback-pause': '!M6 4H10V20H6ZM14 4H18V20H14Z',
    'media-playback-stop': '!M5 5H19V19H5Z',
    # ribbon: Home
    'format-painter': 'M3 3H17V9H3Z M17 6H21V12H11V15|!M9 15H13V22H9Z',
    'format-text-subscript': 'M3 5L13 17M13 5L3 17|M15 15Q15 13 17.5 13Q20 13 20 15Q20 16.5 15 21H21',
    'format-text-superscript': 'M3 8L13 20M13 8L3 20|M15 5Q15 3 17.5 3Q20 3 20 5Q20 6.5 15 11H21',
    'format-clear': 'M2 19L7.5 4H9.5L15 19M4.5 13H12.5|M16 14L22 20M22 14L16 20',
    'format-line-spacing': 'M11 5H21M11 10H21M11 14H21M11 19H21|M5 4V20M2 7L5 4L8 7M2 17L5 20L8 17',
    'format-styles': 'M2 18L7 4H9L14 18M4.5 13H11.5|M14 22L15 19L20 14L22 16L17 21Z',
    'mail-send': 'M2 3H18V13H2Z M2 3L10 9L18 3|M11 19H21M18 16L21 19L18 22',
    'meeting-details': CAL + '|M7 14H17M7 17.5H13',
    'dictate': 'M9 6A3 3 0 0 1 15 6V11A3 3 0 0 1 9 11Z|M5 11Q5 18 12 18Q19 18 19 11M12 18V22M8 22H16',
    'transcribe': 'M2 11V13M5 8V16M8 5V19M11 9V15|M14 7H22M14 12H22M14 17H19',
    'insert-space': 'M2 12H22|M12 9V2M9 5L12 2L15 5M12 15V22M9 19L12 22L15 19',
    'screen-clipping': ('M2 7V2H7M17 2H22V7M22 17V22H17M7 22H2V17'
                        '|M10.8 16A1.8 1.8 0 1 1 7.2 16A1.8 1.8 0 1 1 10.8 16'
                        'M16.8 16A1.8 1.8 0 1 1 13.2 16A1.8 1.8 0 1 1 16.8 16M10.2 14.6L16 6M13.8 14.6L8 6'),
    # ribbon: Insert
    'insert-symbol': 'M9 20V17Q4 14.5 4 10A8 8 0 0 1 20 10Q20 14.5 15 17V20|M3 20H9M15 20H21',
    'insert-equation': 'M8 6Q8 16 5 20M15 6V17Q15 20 19 20|M3 6H21',
    'media-record-audio': 'M13 10V14M16 6V18M19 9V15|!M10 12A4 4 0 1 1 2 12A4 4 0 1 1 10 12Z',
    'media-record-video': 'M2 6H15V18H2Z|M15 10L22 6V18L15 14',
    'online-video': 'M2 4H22V17H2Z M12 17V21M7 21H17|!M10 7.5L15.5 10.5L10 13.5Z',
    # ribbon: Draw
    'tool-pan': ('M7 13V6Q7 4.5 8.5 4.5Q10 4.5 10 6V11M10 5Q10 3 11.5 3Q13 3 13 5V11'
                 'M13 6Q13 4.5 14.5 4.5Q16 4.5 16 6V12M16 8Q16 6.5 17.5 6.5Q19 6.5 19 8V15'
                 'Q19 21 13 21H11Q8 21 6 18L3 13Q2.5 11.5 4 11Q5 10.6 7 13'),
    'ruler': 'M3 15L15 3L21 9L9 21Z|M6 12L8 14M9 9L11.5 11.5M12 6L14 8',
    'ink-to-shape': 'M2 15C3 5 6 5 6 12S9 17 10 9|M14 7H22V17H14Z',
    'ink-to-text': 'M2 15C3 5 6 5 6 12S9 17 10 9|M13 6H22M17.5 6V18',
    'ink-to-math': 'M2 15C3 5 6 5 6 12S9 17 10 9|M12 13L14 12L16 18L19 5H22',
    'ink-replay': 'M20 12A8 8 0 1 1 17.7 6.3M18 2V6.5H13.5|!M10 8.5L15.5 12L10 15.5Z',
    'pen-mode': 'M21 12A9 9 0 1 1 3 12A9 9 0 1 1 21 12Z|M7 17L8 13.5L14.5 7L17 9.5L10.5 16Z',
    # ribbon: History / Review
    'recent-edits': 'M10 21H4V3H14L20 9V10M14 3V9H20|M22 16A6 6 0 1 1 10 16A6 6 0 1 1 22 16M16 13V16L18 17.5',
    'find-by-author': ('M11 7A3.5 3.5 0 1 1 4 7A3.5 3.5 0 1 1 11 7M2 20Q2 13 7.5 13Q10 13 11 14'
                       '|M20 15A3.5 3.5 0 1 1 13 15A3.5 3.5 0 1 1 20 15M19 17.5L22 21'),
    'hide-authors': 'M16 8A4 4 0 1 1 8 8A4 4 0 1 1 16 8M4 21Q4 14 12 14Q20 14 20 21|M3 3L21 21',
    'mark-read': 'M11 18H2V5H20V12M2 5L11 11.5L20 5|M13 17L16 20L22 13',
    'next-unread': 'M10 21H4V3H14L19 8V12M14 3V8H19|M12 17H22M18 13L22 17L18 21',
    'thesaurus': 'M12 6Q8 3 3 4V19Q8 18 12 21Q16 18 21 19V4Q16 3 12 6ZM12 6V21|M6 8.5H9M6 12H9M15 8.5H18M15 12H18',
    'check-accessibility': ('M10.8 4A1.8 1.8 0 1 1 7.2 4A1.8 1.8 0 1 1 10.8 4M2 8.5L9 10L16 8.5M9 10V14L6 21M9 14L12 21'
                            '|M14 17L17 20L22 13'),
    'translate': 'M2 2H13V13H2Z M4.5 10.5L7.5 4.5L10.5 10.5M5.7 8.5H9.3|M16 9H22V22H9V16M15.5 14L20 20M17.75 17L15 20',
    'password': 'M4 10H20V21H4Z M7.5 10V7A4.5 4.5 0 0 1 16.5 7V10|M12 14V17',
    'linked-notes': ('M9 21H4V3H14L20 9V11M14 3V9H20'
                     '|M14.5 14H12.5A2.5 2.5 0 0 0 12.5 19H14.5M17.5 14H19.5A2.5 2.5 0 0 1 19.5 19H17.5M13.5 16.5H18.5'),
    # ribbon: View
    'dock-desktop': 'M2 4H22V20H2Z|!M15 4H22V20H15Z',
    'normal-view': 'M2 4H22V20H2Z|!M2 4H8V20H2Z',
    'tabs-layout': 'M2 3H22V21H2ZM2 8H22M14 3V8|!M2 3H8V8H2Z',
    'immersive-reader': 'M8.5 6Q5.5 4 2 5V19Q5.5 18 8.5 20Q11.5 18 15 19V5Q11.5 4 8.5 6ZM8.5 6V20'
                        '|M17.5 9.5Q19 12 17.5 14.5M20 7Q22.5 12 20 17',
    'page-width': PAGE + '|M7 15H17M9.5 12.5L7 15L9.5 17.5M14.5 12.5L17 15L14.5 17.5',
    'rule-lines': 'M4 3H20V21H4Z|M4 8H20M4 12.5H20M4 17H20',
    'page-color': PAGE + '|!M12 11Q16 15 16 17A4 4 0 0 1 8 17Q8 15 12 11Z',
    'paper-size': 'M4 3H15L20 8V21H4Z|M8 17L15 10M8 13V17H12M11 10H15V14',
    'hide-page-title': 'M3 3H21V21H3Z M7 14H17M7 18H14|M7 8H12M15.5 6L19.5 10M19.5 6L15.5 10',
    'switch-background': ('M16 12A4 4 0 1 1 8 12A4 4 0 1 1 16 12Z|M12 2V5M12 19V22M2 12H5M19 12H22'
                          'M4.9 4.9L7 7M17 17L19.1 19.1M4.9 19.1L7 17M17 7L19.1 4.9'),
    'new-docked-window': 'M2 4H22V20H2ZM15 4V20|M8.5 8V16M4.5 12H12.5',
    'new-window': 'M2 4H22V20H2ZM2 8H22|M12 10.5V17.5M8.5 14H15.5',
    'quick-note': 'M3 3H21V21H9L3 15Z M3 15H9V21|M11 15L12 12L18.5 5.5L20.5 7.5L14 14Z',
    # notebook right-click menu
    'sync-status': 'M21 12A9 9 0 1 1 3 12A9 9 0 1 1 21 12|M7.5 11L10 8.5H16.5M16.5 13L14 15.5H7.5',
    'document-properties': 'M5 2H15L20 7V22H5Z M15 2V7H20|M8 12H17M8 16H17M8 19.5H13',
    'notebook-close': 'M3 2H15V21H3Z M6 6H12V9H6Z|M16 15L22 21M22 15L16 21',
}

for align, short in [('left', 'M3 10H15'), ('right', 'M9 10H21'), ('center', 'M6 10H18')]:
    PATHS['format-justify-' + align] = 'M3 5H21M3 15H21|' + short + short.replace('10', '20')
for what, box, x, y in [('row', 'M3 3H21V12H3ZM3 7H21', 12, 18),
                        ('column', 'M3 3H12V21H3ZM7 3V21', 18, 12)]:
    minus = f'M{x-3} {y}h6'
    PATHS['edit-table-delete-' + what] = box + '|' + minus
    for side in (['above', 'below'] if what == 'row' else ['left', 'right']):
        PATHS['edit-table-insert-' + what + '-' + side] = box + '|' + minus + f'M{x} {y-3}v6'

ALIASES = {
    'dialog-cancel': 'dialog-close', 'edit-none': 'dialog-close', 'edit-find': 'search',
    'edit-undo-history': 'view-history', 'edit-reset': 'view-history', 'edit-redo': 'edit-undo',
    'edit-rename': 'draw-freehand', 'accessories-text-editor': 'draw-freehand',
    'draw-eraser': 'edit-clear', 'link': 'insert-link', 'user-trash': 'edit-delete',
    'arrow-down': 'go-down', 'arrow-up': 'go-up', 'arrow-right': 'go-next',
    'object-rotate-right': 'object-rotate-left', 'document-open': 'folder-open',
    'system-file-manager': 'folder',
    'always-on-top': 'window-pin', 'notebook-recycle-bin': 'edit-delete',
    'page-versions': 'view-history', 'format-background': 'games-config-background',
    'page-templates': 'document-new-from-template', 'date-time': 'view-calendar-time-spent',
}
STYLES = [('chisel', 'miter', 'square', 1.8), ('ink', 'round', 'round', 2),
          ('block', 'bevel', 'square', 2.65), ('onenote', 'round', 'round', 1.55)]
PALETTES = {'dark': ('#e5ebf2', '#7ed9cf'), 'light': ('#273347', '#00766f')}


# OneNote ribbon: fine neutral outlines with action-specific colour cues.
# A named action can override a shared alias (e.g. Page Versions vs History).
ONE_PATHS = {
    # Portrait cover, centred label and three compact tabs from the sidebar reference.
    'folder-notes': ('!M20.25 6.5H22.25V10H20.25Z M20.25 11H22.25V14.5H20.25Z M20.25 15.5H22.25V19H20.25Z'
                     '|!M3.5 1H17.5Q19 1 19 2.5V21.5Q19 23 17.5 23H3.5Q2 23 2 21.5V2.5Q2 1 3.5 1Z M6.5 5.5H14.5V8H6.5Z'),
    'edit-undo': 'M3 3V11H11M3 11L9 5C16-2 26 8 18 15L10 21',
    'edit-paste': 'M7 4H4V20H10M15 4H18V7M8 2H14V6H8Z M12 9H21V22H12Z',
    'edit-copy': 'M8 17H3V3H12V6M9 8H17L21 12V21H9ZM17 8V12H21',
    'format-painter': 'M3 12L10 19L16 13L14 11L21 5L19 3L12 10L10 8ZM6 10L12 16M2 17L7 22',
    'format-text-bold': '!M6 4H13C19 4 20 10 16 11.5C21 13 20 20 13 20H6ZM10 7V10.5H13C16 10.5 16 7 13 7ZM10 13.5V17H13C17 17 17 13.5 13 13.5Z',
    'format-text-italic': '!M10 4H19V6H16L11 18H14V20H5V18H8L13 6H10Z',
    'format-text-underline': 'M6 4V11C6 19 18 19 18 11V4M5 20H19',
    'format-text-strikethrough': 'M1 12H23M7 9Q2 6 2 13Q2 19 7 16M7 8V17M10 4V17Q16 18 16 13Q16 7 10 9M22 9Q18 7 18 13Q18 18 22 17',
    'format-fill-color': 'M4 16L6 12L16 2L21 7L11 17L7 18ZM6 12L11 17|!M2 20H22V23H2Z',
    'format-clear': '|M5 5L19 19M19 5L5 19',
    'format-list-unordered': 'M9 5H21M9 12H21M9 19H21|!M2 3.5H5V6.5H2ZM2 10.5H5V13.5H2ZM2 17.5H5V20.5H2Z',
    'checkbox': 'M3 3H17V17H3Z M6 9L9 12L14 6|M20 17A4 4 0 1 1 12 17A4 4 0 1 1 20 17M19 20L22 23',
    'mail-send': 'M2 9L12 3L22 9V20H2ZM2 9L12 15L22 9M2 20L9 13M22 20L15 13',
    'insert-table': 'M2 4H22V20H2ZM2 9H22M2 14.5H22M9 9V20M15 9V20',
    'insert-space': 'M2 10H22V14H2Z|M12 2V8M8 6L12 2L16 6M12 16V22M8 18L12 22L16 18',
    'mail-attachment': 'M6 10V16C6 24 18 24 18 16V6C18 0 9 0 9 6V16C9 19 14 19 14 16V7',
    'document-print-preview': PAGE + ' M7 13H16M7 17H13',
    'screen-clipping': 'M3 7V3H7M17 3H21V7M6 10H22V21H6Z|M2 9V11M2 14V16M2 19V21',
    'insert-image': 'M2 4H22V20H2ZM18 9A1.5 1.5 0 1 1 15 9A1.5 1.5 0 1 1 18 9|!M3 16L9 10L15 16L18 13L21 16V19H3Z',
    'page-templates': PAGE + ' M7 7H11M7 11H11|!M7 14H17V19H7Z',
    'insert-link': 'M9 7H7A5 5 0 1 0 7 17H9M15 7H17A5 5 0 1 1 17 17H15M7 12H17',
    'online-video': 'M12 18H2V4H22V10M9 18V21H5|M22 16A5 5 0 1 1 12 16A5 5 0 1 1 22 16M16 14L19 16L16 18Z',
    'transcribe': 'M3 4H10M3 8H8M3 12H8M3 16H9M3 20H17|M13 5A3 3 0 0 1 19 5V10A3 3 0 0 1 13 10ZM10 10A6 6 0 0 0 22 10M16 16V20',
    'edit-select-text': 'M5 2L19 13L13 14L17 21L13 22L9 15L5 19Z',
    'edit-select-lasso': 'M17 19C-4 24-2 2 12 2C24 2 25 16 15 18Q12 20 21 22',
    'format-background': 'M2 3H22V21H2Z|M7 3V21M2 8H22M2 13H22M2 18H22',
    'page-versions': 'M10 18H4V2H14L20 8V11M14 2V8H20|!M8 9H14L18 13V22H8Z',
    'notebook-recycle-bin': 'M3 5H21M9 5V2H15V5M5 5L6 21H18L19 5M9 9V18M12 9V18M15 9V18',
    'recent-edits': 'M8 19A9 9 0 1 1 20 9M11 5V11L13 12|!M9 22L10 18L20 8L23 11L13 21Z',
    'find-by-author': 'M16 8A6 6 0 1 1 4 8A6 6 0 1 1 16 8M9 14Q3 15 2 21|M20 16A4 4 0 1 1 12 16A4 4 0 1 1 20 16M19 19L22 22',
    'hide-authors': 'M12 21H3V3H20V12M7 7H16M7 11H14M7 15H10|M20 15A3 3 0 1 1 14 15A3 3 0 1 1 20 15M12 22Q17 14 22 22',
    'mark-read': 'M11 21H4V3H15L20 8V11M15 3V8H20M7 8H11M7 12H14M7 16H10|M13 17L16 20L22 13',
    'tools-check-spelling': 'M6 7Q2 5 2 9Q2 12 6 10M6 6V11M10 2V11Q15 12 15 8Q15 5 10 7M22 6Q18 5 18 9Q18 12 22 11|M6 16L11 21L20 13',
    'check-accessibility': 'M10 21H3V3H13L18 8V10M13 3V8H18|M19 11A2 2 0 1 1 15 11A2 2 0 1 1 19 11M12 14L17 15L22 14M17 15V18L14 22M17 18L20 22',
    'languages': 'M2 20L8 5L14 20M5 14H11|M13 5H22M17 2V5M15 8L21 14M20 5Q19 11 14 14',
    'linked-notes': 'M8 15V3H21V19H17|!M2 11H15V22H2ZM5 19V13H6L10 17V13H11V20H10L6 16V19Z',
    'dock-desktop': 'M2 3H22V21H2ZM2 7H22M14 7V21|!M15 8H21V20H15Z',
    'view-fullscreen': 'M2 3H22V21H2ZM7 3V21|M19 12H10L14 8M10 12L14 16',
    'normal-view': 'M2 3H22V21H2ZM2 7H22M15 7V21M18 10H19M18 13H19M18 16H19|!M3 8H14V20H3Z',
    'tabs-layout': 'M2 3H22V21H2ZM2 7H22M7 7V21M16 7V21M9 11H13M9 15H13|!M3 8H6V20H3Z',
    'zoom-original': 'M5 2H19V22H5ZM8 7H16M8 11H16M8 15H16',
    'page-width': 'M4 16V3H20V16|M2 19H22M5 16L2 19L5 22M19 16L22 19L19 22',
    'rule-lines': 'M2 3H22V21H2ZM7 3V21|M3 8H21M3 13H21M3 18H21',
    'page-color': 'M3 12L12 3L20 11L11 19ZM6 2L13 9M5 12H18M20 14L18 18H22Z|!M2 20H22V23H2Z',
    'paper-size': 'M7 5H20V21H7Z|M3 3V21M1 6L3 3L5 6M11 2H22M19 1L22 2L19 4',
    'new-window': 'M12 5H22V21H2V12M12 9H22|M6 2V11M2 6H11',
    'new-docked-window': 'M2 3H22V21H2ZM2 7H22M14 7V21|!M15 8H21V20H15ZM3 15H11V20H3Z',
    'quick-note': 'M3 3H21V15L15 21H3ZM15 21V15H21',
    'always-on-top': 'M12 2L22 12M14 4L8 9L5 8L3 10L14 21L16 19L15 16L20 10M8 16L2 22',
}


def one_note(name, key, palette):
    dark = palette == PALETTES['dark']
    neutral = '#f5f5f5' if dark else '#353535'
    cyan = '#58d5ff' if dark else '#0078b8'
    green = '#84e8ab' if dark else '#138246'
    gold = '#ffda35' if dark else '#bc7900'
    if name in ONE_PATHS:
        key = name
    if key in ONE_PATHS:
        paths = ONE_PATHS[key]
    elif key in MASTERS:
        paths = MASTERS[key][1]
    else:
        paths = PATHS[key]
    accent = cyan
    if key == 'folder-notes':
        # Keep the cover replaceable for explicit notebook colour overrides.
        return paths, (gold, palette[1])
    if key in ('format-clear', 'page-versions', 'page-templates', 'format-fill-color'):
        accent = gold
    elif key in ('tools-check-spelling', 'new-window', 'translate', 'dialog-ok', 'mark-read'):
        accent = green
    elif key == 'linked-notes':
        accent = '#f583ee' if dark else '#9c30a6'
    elif key in ('hide-page-title', 'edit-delete', 'edit-table-delete-row', 'edit-table-delete-column'):
        accent = '#ff9684' if dark else '#c53c28'
    elif key in ('edit-cut', 'format-text-subscript', 'format-text-superscript', 'ruler',
                 'insert-equation', 'insert-symbol', 'clock', 'password', 'switch-background',
                 'media-record-audio', 'media-record-video', 'view-calendar-day', 'mail-attachment'):
        accent = neutral
    if key == 'format-fill-color':
        accent = '#fff000' if dark else '#dfac00'
    if key in ('list-add', 'dialog-ok'):
        neutral = green
    elif key == 'translate':
        neutral = cyan
    return paths, (neutral, accent)


def render(name, index, palette):
    family, join, cap, width = STYLES[index]
    key = ALIASES.get(name, name)
    if family == 'onenote':
        paths, palette = one_note(name, key, palette)
    elif key in MASTERS:
        paths = MASTERS[key][index]
        if family == 'block':
            width = 2.5
    else:
        paths = PATHS[key]
    if family == 'ink':
        palette = (palette[0], palette[0])
    transform = ''
    if name in ('edit-redo', 'object-rotate-right', 'edit-table-insert-column-left'):
        transform = ' transform="translate(24 0) scale(-1 1)"'
    elif name == 'edit-table-insert-row-above':
        transform = ' transform="translate(0 24) scale(1 -1)"'
    result = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" '
              f'stroke-linejoin="{join}" stroke-linecap="{cap}" stroke-width="{width}">']
    for path, color in zip(paths.split('|'), palette):
        if not path:
            continue
        paint = (f'fill="{color}" fill-rule="evenodd"' if path.startswith('!')
                 else f'fill="none" stroke="{color}"')
        result.append(f'<path d="{path.lstrip("!")}" {paint}{transform}/>')
    return ''.join(result) + '</svg>'


if __name__ == '__main__':
    for i, style in enumerate(STYLES):
        for mode, colors in PALETTES.items():
            directory = Path(sys.argv[1]) / style[0] / mode
            directory.mkdir(parents=True, exist_ok=True)
            for name in sorted(MASTERS.keys() | PATHS.keys() | ALIASES.keys()):
                file = directory / (name + '.svg')
                svg = render(name, i, colors)
                if not file.exists() or file.read_text() != svg:
                    file.write_text(svg)
