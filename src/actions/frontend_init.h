/*
 * src/actions/frontend_init.h
 * Hotkeys + frontend events (no Qt needed).
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
void mh_frontend_init(void);
void mh_frontend_shutdown(void);

#ifdef MH_WITH_QT
/* Implemented in ui/dock.cpp (Qt builds only). Called on the UI thread. */
void mh_dock_init(void);
void mh_dock_shutdown(void);
#endif
