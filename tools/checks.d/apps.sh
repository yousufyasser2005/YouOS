# rebuild.sh source-tree checks of the apps lane (only that lane edits this file).
#   chk "what" "text that must be there" file...     have file
# "$DESK" = desktop.c and the apps/ files, for code that may sit in either.
chk 'transfer window'                                    xfer_pump                        "${DESK[@]}"
chk 'delete job'                                         ft_job_start_delete              user/src/fs_tree.h
chk 'big chunks (1MB copy chunks)'                       'define FT_CHUNK       1048576'  user/src/fs_tree.h
chk 'background copy worker (copyd)'                     xw_poll                          user/src/xfer_proto.h
chk 'text engine + new Notepad'                          npx_new_window                   user/src/notepad.h
chk 'Open/Save dialog trace ([npx] lines)'               npx_tr                           user/src/notepad.h
chk 'double-click window 60 ticks (dialog fix)'          NPX_DBLCLICK_TICKS               user/src/notepad.h
chk 'size/date formatter'                                fmz_size                         user/src/fmtsize.h
chk 'library classes (every extension)'                  lib_classify                     user/src/libclass.h
chk 'library index'                                      li_step                          user/src/libindex.h
chk 'file manager view model'                            fmv_layout                       user/src/fmview.h
chk 'file size units switch'                             fmz_set_binary                   user/src/fmtsize.h
chk 'file manager (new window)'                          fm_click                         "${DESK[@]}"
chk 'image decoders with caller limits'                  png_decode_ex                    user/src/png_decoder.h
chk 'wallpaper from any BMP/PNG/JPEG'                    wall_set                         "${DESK[@]}"
chk 'settings window view model'                         sv_hit                           user/src/setview.h
chk 'settings window (new pages)'                        settings_page                    "${DESK[@]}"
chk 'picture chooser'                                    ch_layout                        user/src/chooser.h
chk 'time zones'                                         tz_civil                         user/src/tzone.h
chk 'dialog text fields in the desktop'                  fld_draw                         "${DESK[@]}"
chk 'dialog field menu in the desktop'                   fm_dlg_field_at                  "${DESK[@]}"
chk 'dialog field polish (drag-select)'                  fld_drag_frame                   "${DESK[@]}"
chk 'batched delete in the file manager'                 ft_unlinkv_buf                   user/src/fs_tree.h
chk 'folder sizes (walk)'                                fsz_start                        user/src/foldersize.h
chk 'folder sizes in the desktop'                        fm_fsz_update                    "${DESK[@]}"
chk 'folder size cache (Size column)'                    dc_pick                          user/src/dircache.h
chk 'thumbnails in the desktop'                          fm_thumb_update                  "${DESK[@]}"
chk 'File Manager multi-select'                          fm_queue_pump                    "${DESK[@]}"
chk open_picture_chooser                                 open_picture_chooser             "${DESK[@]}"
chk units_read_old                                       units_read_old                   "${DESK[@]}"
have user/src/msel.h
have user/src/clockset.h
have user/src/thumbs.h
have user/src/dircache.h
have user/src/copyd.c
have user/src/apps/about.h
have user/src/apps/calculator.h
have user/src/apps/files.h
have user/src/apps/media_playback.h
have user/src/apps/media_windows.h
have user/src/apps/settings_input.h
have user/src/apps/settings_pages.h
have user/src/apps/settings_window.h
have user/src/apps/transfer.h
have user/src/apps/transfer_window.h
