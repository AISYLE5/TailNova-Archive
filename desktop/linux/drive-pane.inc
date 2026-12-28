// SPDX-License-Identifier: BSD-3-Clause
// The helper performs scoped LocalAPI publication work as the desktop user. GTK renders its
// interaction in the current stack page (also works on native Wayland).
struct DrivePane:std::enable_shared_from_this<DrivePane> {
    GtkWidget *root{},*body{},*entry{},*localList{},*formRow{},*addButton{},*copyAddress{},*renameHint{};
    bool editing=false;
    int renameIndex=-1;
    Core* core{};vector<GtkWidget*> adaptiveRows;bool compact=false,stackActions=false;
    bool homeFrame=false,onlyGuide=false,unavailableFrame=false,canShare=false,canAccess=false;guint recheck=0;
    string issue;
    bool stable()const{return homeFrame||onlyGuide||unavailableFrame;}
    vector<string> snapshot;
    GSubprocess *process{};GDataInputStream *input{};GCancellable *cancel=g_cancellable_new();
    bool closed=false,pending=false,formFlow=false;string helper;
    ~DrivePane(){g_clear_object(&input);g_clear_object(&process);g_clear_object(&cancel);}
    void cancelRetry(){if(recheck){g_source_remove(recheck);recheck=0;}}
    // A cached stable frame may remain visible while a fresh helper starts or
    // rechecks permissions. Disable its actions (not the folder text) until
    // that helper has supplied a new workspace; never replay a stale row index.
    static void enableActions(GtkWidget* widget,bool enabled){
        if(GTK_IS_BUTTON(widget)||GTK_IS_MENU_BUTTON(widget)||GTK_IS_ENTRY(widget)){
            gtk_widget_set_sensitive(widget,enabled);return;
        }
        for(auto child=gtk_widget_get_first_child(widget);child;child=gtk_widget_get_next_sibling(child))enableActions(child,enabled);
    }
    void dropHelper(){pending=false;if(body&&!closed)enableActions(body,false);if(process)g_subprocess_force_exit(process);g_clear_object(&input);g_clear_object(&process);}
    void stop(){closed=true;cancelRetry();g_cancellable_cancel(cancel);dropHelper();}
    bool visible()const{
        if(!gtk_widget_get_mapped(root))return false;
        auto* top=gtk_widget_get_root(root);
        auto* surface=GTK_IS_NATIVE(top)?gtk_native_get_surface(GTK_NATIVE(top)):nullptr;
        return !surface||!GDK_IS_TOPLEVEL(surface)||!(gdk_toplevel_get_state(GDK_TOPLEVEL(surface))&GDK_TOPLEVEL_STATE_MINIMIZED);
    }
    void windowHidden(){hidden();} // preserve an in-progress edit/write, never interrupt it on minimize
    void armRetry(){
        if(recheck||closed||!visible()||(!onlyGuide&&!unavailableFrame))return;
        auto top=gtk_widget_get_root(root);
        if(!GTK_IS_WINDOW(top)||!gtk_window_is_active(GTK_WINDOW(top)))return;
        recheck=g_timeout_add_seconds(60,+[](gpointer data)->gboolean{
            auto s=static_cast<DrivePane*>(data);
            if(s->closed||!s->visible()||(!s->onlyGuide&&!s->unavailableFrame)){
                s->recheck=0;return G_SOURCE_REMOVE;
            }
            auto window=gtk_widget_get_root(s->root);
            if(!GTK_IS_WINDOW(window)||!gtk_window_is_active(GTK_WINDOW(window))){
                s->recheck=0;
                return G_SOURCE_REMOVE;
            }
            s->refresh();
            return G_SOURCE_CONTINUE;
        },this);
    }
    void editActions(bool active){
        editing=active;
        if(addButton){
            const bool hide=active&&renameIndex<1;
            // Reserve the native button's width and height while editing; do
            // not expose an invisible duplicate action to keyboard or AT.
            gtk_widget_set_opacity(addButton,hide?0:1);
            gtk_widget_set_can_target(addButton,!hide);
            gtk_widget_set_focusable(addButton,!hide);
            gtk_accessible_update_state(GTK_ACCESSIBLE(addButton),GTK_ACCESSIBLE_STATE_HIDDEN,hide,-1);
        }
        // WebDAV uses the already displayed fixed address, never the helper
        // pipe, so copying it cannot change the in-progress publication.
        if(active&&copyAddress)gtk_widget_set_sensitive(copyAddress,TRUE);
    }
    void stableFrame(){
        formFlow=false;renameIndex=-1;editActions(false);
        if(!visible()){cancelRetry();dropHelper();return;}
        if(onlyGuide||unavailableFrame)armRetry();else cancelRetry();
    }
    void hidden(){
        cancelRetry();
        // A pending confirmation or text-entry form belongs to the current
        // workspace and survives a tab change. An idle/read-only helper does not.
        if(!formFlow)dropHelper();
    }
    static GtkWidget* label(GtkBox* b,const char* s,const char* style=nullptr){
        auto w=gtk_label_new(s);gtk_label_set_xalign(GTK_LABEL(w),0);gtk_label_set_wrap(GTK_LABEL(w),TRUE);gtk_label_set_wrap_mode(GTK_LABEL(w),PANGO_WRAP_WORD_CHAR);
        if(style)gtk_widget_add_css_class(w,style);
        gtk_box_append(b,w);return w;
    }
    void clear(){adaptiveRows.clear();entry=localList=formRow=addButton=copyAddress=renameHint=nullptr;while(auto w=gtk_widget_get_first_child(body))gtk_box_remove(GTK_BOX(body),w);}
    void loading(const char* message){
        homeFrame=onlyGuide=unavailableFrame=false;clear();
        label(GTK_BOX(body),message,"dim-label");
    }
    void unavailable(const char* message){
        canShare=canAccess=false;snapshot.clear();
        if(unavailableFrame&&issue==message&&gtk_widget_get_first_child(body))return;
        issue=message;loading(issue.c_str());unavailableFrame=true;
        auto b=gtk_button_new_with_label(tr("重试","Try again"));gtk_widget_set_halign(b,GTK_ALIGN_START);
        gtk_box_append(GTK_BOX(body),b);g_signal_connect_swapped(b,"clicked",G_CALLBACK(+[](DrivePane* p){p->refresh();}),this);
    }
    void problem(const char* message){
        if(closed)return;
        dropHelper();unavailable(message);stableFrame();
        if(visible())enableActions(body,true); // retry is local, not a helper command
    }
    // Global refresh updates an already-open sharing workspace without losing
    // an in-progress rename or confirmation form.
    void refresh(){
        if(closed||!visible())return;
        if(!process){start();return;}
        if(pending&&stable()&&!formFlow)send("refresh");
    }
    void send(const char* value){
        if(closed || !pending || !process)return;
        pending=false;enableActions(body,false);gchar* b64=value?g_base64_encode((const guchar*)value,strlen(value)):nullptr;
        string line=string(b64?b64:"-")+"\n";g_free(b64);GError* e=nullptr;
        // Direct replies are small and the child is already blocked in readline.
        if(!g_output_stream_write_all(g_subprocess_get_stdin_pipe(process),line.data(),line.size(),nullptr,cancel,&e)){
            problem(e?e->message:"Taildrive");g_clear_error(&e);return;
        }
        // A read-only refresh must not replace an already confirmed page with
        // a guide or loading frame. Keep it until the helper supplies a result.
        if(homeFrame&&(!value||strcmp(value,"refresh"))){
            if(!editing&&value&&(!strcmp(value,"add")||g_str_has_prefix(value,"rename:")))editActions(true);
            else if(editing)editActions(true);
            formFlow=true;cancelRetry(); // keep rows visible and disabled until new workspace
        }else if(!value||strcmp(value,"refresh")||!stable()){
            formFlow=true;cancelRetry();loading(tr("正在读取…","Loading…"));
        }
        read();
    }
    GtkWidget* small(GtkBox* box,const char* caption,const char* reply){
        auto* b=gtk_button_new_with_label(caption);
        g_object_set_data_full(G_OBJECT(b),"tn-answer",g_strdup(reply),g_free);
        g_signal_connect(b,"clicked",G_CALLBACK(+[](GtkButton* w,gpointer data){
            auto* p=static_cast<DrivePane*>(data);auto* val=static_cast<const char*>(g_object_get_data(G_OBJECT(w),"tn-answer"));
            if(!gtk_widget_is_sensitive(GTK_WIDGET(w)))return;
            if(g_str_has_prefix(val,"stop:")){
                auto* row=gtk_widget_get_ancestor(GTK_WIDGET(w),GTK_TYPE_LIST_BOX_ROW);
                p->confirmStop(gtk_list_box_row_get_index(GTK_LIST_BOX_ROW(row)),val);
            }else if(!strcmp(val,"!back")){
                p->cancelStop();
            }else if(g_str_has_prefix(val,"!stop:")){
                string action=val+1;p->send(action.c_str());
            }else if(!strcmp(val,"!entry")){
                if(p->entry) {string answer=gtk_editable_get_text(GTK_EDITABLE(p->entry));p->send(answer.c_str());}
            }else{
                if(g_str_has_prefix(val,"rename:"))
                    p->renameIndex=gtk_list_box_row_get_index(GTK_LIST_BOX_ROW(gtk_widget_get_ancestor(GTK_WIDGET(w),GTK_TYPE_LIST_BOX_ROW)));
                string answer=val;p->send(answer=="!cancel"?nullptr:answer.c_str());
            }
        }),this);
        gtk_box_append(box,b);return b;
    }
    static void inset(GtkWidget* w,int x,int y){
        gtk_widget_set_margin_start(w,x);gtk_widget_set_margin_end(w,x);
        gtk_widget_set_margin_top(w,y);gtk_widget_set_margin_bottom(w,y);
    }
    void setCompact(bool small,bool tiny){
        stackActions=tiny;
        compact=small;
        for(auto row:adaptiveRows){
            bool column=gtk_widget_has_css_class(row,"tn-share-actions")?tiny:small;
            gtk_orientable_set_orientation(GTK_ORIENTABLE(row),column?GTK_ORIENTATION_VERTICAL:GTK_ORIENTATION_HORIZONTAL);
        }
    }
    GtkBox* adaptive(GtkBox* parent,int spacing){
        auto* box=gtk_box_new(compact?GTK_ORIENTATION_VERTICAL:GTK_ORIENTATION_HORIZONTAL,spacing);
        gtk_box_append(parent,box);adaptiveRows.push_back(box);return GTK_BOX(box);
    }
    GtkBox* listRow(int vertical=10){
        auto* row=gtk_list_box_row_new();gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(row),FALSE);
        auto* box=gtk_box_new(GTK_ORIENTATION_VERTICAL,6);inset(box,12,vertical);
        gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row),box);gtk_list_box_append(GTK_LIST_BOX(localList),row);
        return GTK_BOX(box);
    }
    GtkBox* folderIdentity(GtkBox* line){
        auto* identity=GTK_BOX(gtk_box_new(GTK_ORIENTATION_HORIZONTAL,10));
        gtk_widget_set_hexpand(GTK_WIDGET(identity),TRUE);gtk_box_append(line,GTK_WIDGET(identity));
        auto* ico=makeIcon(ui::Icon::Folder);
        gtk_widget_add_css_class(ico,"tn-folder");gtk_widget_set_valign(ico,GTK_ALIGN_CENTER);gtk_box_append(identity,ico);
        auto* words=gtk_box_new(GTK_ORIENTATION_VERTICAL,0);
        gtk_widget_set_hexpand(words,TRUE);gtk_box_append(identity,words);
        return GTK_BOX(words);
    }
    static void singleLine(GtkWidget* w,PangoEllipsizeMode mode){
        gtk_label_set_wrap(GTK_LABEL(w),FALSE);
        gtk_label_set_ellipsize(GTK_LABEL(w),mode);
        gtk_label_set_selectable(GTK_LABEL(w),TRUE);
        gtk_label_set_max_width_chars(GTK_LABEL(w),1);
        gtk_widget_set_tooltip_text(w,gtk_label_get_text(GTK_LABEL(w)));
    }
    void folderRow(size_t i){
        auto* line=adaptive(listRow(7),6);
        auto* words=folderIdentity(line);
        auto* name=label(words,snapshot[i].c_str(),"tn-folder-name");
        singleLine(name,PANGO_ELLIPSIZE_END);
        singleLine(label(words,snapshot[i+1].c_str(),"tn-folder-path"),PANGO_ELLIPSIZE_MIDDLE);
        auto* actions=GTK_BOX(gtk_box_new(stackActions?GTK_ORIENTATION_VERTICAL:GTK_ORIENTATION_HORIZONTAL,6));
        adaptiveRows.push_back(GTK_WIDGET(actions));
        gtk_widget_add_css_class(GTK_WIDGET(actions),"tn-share-actions");
        gtk_box_append(line,GTK_WIDGET(actions));
        gtk_widget_set_halign(GTK_WIDGET(actions),GTK_ALIGN_END);gtk_widget_set_valign(GTK_WIDGET(actions),GTK_ALIGN_CENTER);

        const auto idx=std::to_string((i-3)/2);
        auto* rename=small(actions,ui::share::rename.get(),("rename:"+idx).c_str());
        auto* stop=small(actions,ui::share::stop.get(),("stop:"+idx).c_str());
        gtk_widget_add_css_class(stop,"tn-stop");
        gtk_widget_add_css_class(rename,"tn-rename");
        gtk_widget_set_tooltip_text(stop,ui::share::stopHint.get());
        for(auto* b:{rename,stop}){
            auto desc=string(gtk_button_get_label(GTK_BUTTON(b)))+" · "+snapshot[i];
            gtk_accessible_update_property(GTK_ACCESSIBLE(b),GTK_ACCESSIBLE_PROPERTY_LABEL,desc.c_str(),-1);
        }
    }
    void home(){
        clear();homeFrame=true;onlyGuide=unavailableFrame=false;
        if(!snapshot[1].empty())label(GTK_BOX(body),snapshot[1].c_str(),"dim-label");
        localList=gtk_list_box_new();gtk_widget_add_css_class(localList,"boxed-list");gtk_widget_add_css_class(localList,"tn-section-card");gtk_widget_add_css_class(localList,"tn-share-list");
        gtk_list_box_set_selection_mode(GTK_LIST_BOX(localList),GTK_SELECTION_NONE);gtk_box_append(GTK_BOX(body),localList);
        if(canShare){
            auto* head=listRow(0);
            inset(GTK_WIDGET(head),0,0);
            gtk_widget_add_css_class(gtk_widget_get_parent(GTK_WIDGET(head)),"tn-share-head");
            auto* bar=GTK_BOX(gtk_box_new(GTK_ORIENTATION_HORIZONTAL,6));gtk_box_append(head,GTK_WIDGET(bar));
            auto* heading=label(bar,ui::share::folders.get(),"title-3");gtk_widget_set_hexpand(heading,TRUE);
            auto* add=addButton=small(bar,ui::share::add.get(),"add");gtk_widget_add_css_class(add,"tn-primary");gtk_widget_set_valign(add,GTK_ALIGN_CENTER);
            buttonIcon(add,ui::Icon::Add);gtk_widget_set_halign(add,GTK_ALIGN_END);
        }
        if(canShare){
            if(snapshot.size()>3){
                for(size_t i=3;i+1<snapshot.size();i+=2)folderRow(i);
            }else{
                auto* empty=listRow(14);
                if(snapshot[2].empty()||snapshot[2]==tr("\u5c1a\u672a\u5171\u4eab\u4efb\u4f55\u6587\u4ef6\u5939","No folders shared yet")){
                    label(empty,ui::share::noFolders.get(),"heading");label(empty,ui::share::emptyHint.get(),"dim-label");
                }else label(empty,snapshot[2].c_str(),"dim-label");
            }
        }
        if(canShare)gtk_widget_add_css_class(gtk_widget_get_last_child(localList),"tn-last-folder");
        if(canAccess){
            auto* row=listRow();
            auto* connection=gtk_widget_get_parent(GTK_WIDGET(row));
            gtk_widget_add_css_class(connection,"tn-connection");
            if(canShare)gtk_widget_set_margin_top(connection,16);
            auto* slot=adaptive(row,6);
            auto* details=GTK_BOX(gtk_box_new(GTK_ORIENTATION_VERTICAL,4));gtk_box_append(slot,GTK_WIDGET(details));
            gtk_widget_set_hexpand(GTK_WIDGET(details),TRUE);
            auto* title=GTK_BOX(gtk_box_new(GTK_ORIENTATION_HORIZONTAL,10));gtk_box_append(details,GTK_WIDGET(title));
            label(title,ui::share::webdavLabel.get(),"heading");
            label(title,(string("●  ")+ui::share::accessEnabled.get()).c_str(),"tn-access");
            auto* address=label(details,ui::share::webdavAddress,"tn-address-slot");
            gtk_label_set_selectable(GTK_LABEL(address),TRUE);
            gtk_label_set_max_width_chars(GTK_LABEL(address),1);
            gtk_widget_set_hexpand(address,TRUE);
            gtk_widget_set_direction(address,GTK_TEXT_DIR_LTR);
            auto* copy=copyAddress=gtk_button_new_with_label(ui::share::copyWebdav.get());
            buttonIcon(copy,ui::Icon::Copy);gtk_widget_set_valign(copy,GTK_ALIGN_CENTER);gtk_widget_set_halign(copy,GTK_ALIGN_END);
            gtk_widget_add_css_class(copy,"tn-action");gtk_box_append(slot,copy);
            g_signal_connect(copy,"clicked",G_CALLBACK(+[](GtkWidget* button,gpointer data){
                auto* pane=static_cast<DrivePane*>(data);
                gdk_clipboard_set_text(gtk_widget_get_clipboard(button),ui::share::webdavAddress);
                pane->core->toast(ui::share::webdavCopied.get());
            }),this);
        }
    }
    void guide(){
        if(onlyGuide&&gtk_widget_get_first_child(body))return;
        clear();homeFrame=unavailableFrame=false;onlyGuide=true;
        label(GTK_BOX(body),ui::share::setupNote.get());
        address();policyCode();
    }
    void address(){
        auto link=GTK_LABEL(label(GTK_BOX(body),""));
        auto markup=g_markup_printf_escaped("<a href=\"%s\">%s</a>",ui::share::policyUrl,ui::share::policyUrl);
        gtk_label_set_markup(link,markup);g_free(markup);
        gtk_widget_add_css_class(GTK_WIDGET(link),"tn-policy-address");
        gtk_widget_set_direction(GTK_WIDGET(link),GTK_TEXT_DIR_LTR);
    }
    void policyCode(){
        const auto json=tutorial::document();
        auto code=label(GTK_BOX(body),json.c_str(),"monospace");
        gtk_widget_set_direction(code,GTK_TEXT_DIR_LTR);
        gtk_label_set_selectable(GTK_LABEL(code),TRUE);
        gtk_widget_set_hexpand(code,TRUE);
    }
    void closeForm(){
        entry=nullptr;
        if(renameHint){gtk_box_remove(GTK_BOX(body),renameHint);renameHint=nullptr;}
        if(formRow&&localList){
            std::erase_if(adaptiveRows,[&](GtkWidget* row){return gtk_widget_is_ancestor(row,formRow);});
            gtk_list_box_remove(GTK_LIST_BOX(localList),formRow);
            for(auto row=gtk_widget_get_first_child(localList);row;row=gtk_widget_get_next_sibling(row))
                gtk_widget_set_visible(row,TRUE);
        }
        formRow=nullptr;
    }
    GtkBox* inlineForm(bool rename=false){
        closeForm();
        formRow=gtk_list_box_row_new();
        int index=canShare?1:0;
        if(rename&&renameIndex>0){
            index=renameIndex;
            if(auto row=gtk_list_box_get_row_at_index(GTK_LIST_BOX(localList),index)){
                if(gtk_widget_has_css_class(GTK_WIDGET(row),"tn-last-folder"))gtk_widget_add_css_class(formRow,"tn-last-folder");
                gtk_widget_set_visible(GTK_WIDGET(row),FALSE);
            }
        }
        gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(formRow),FALSE);
        auto* box=gtk_box_new(GTK_ORIENTATION_VERTICAL,6);inset(box,12,rename?7:10);gtk_widget_add_css_class(box,"tn-share-form");
        auto reveal=GTK_REVEALER(gtk_revealer_new());
        gtk_revealer_set_transition_type(reveal,rename?GTK_REVEALER_TRANSITION_TYPE_NONE:GTK_REVEALER_TRANSITION_TYPE_SLIDE_DOWN);
        gtk_revealer_set_transition_duration(reveal,rename?0:160);
        gtk_revealer_set_child(reveal,box);
        gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(formRow),GTK_WIDGET(reveal));
        gtk_list_box_insert(GTK_LIST_BOX(localList),formRow,index);
        gtk_revealer_set_reveal_child(reveal,TRUE);
        enableActions(body,false);if(editing)editActions(true);
        return GTK_BOX(box);
    }
    void cancelStop(){
        if(!pending||!formRow)return;
        int index=renameIndex;
        closeForm();enableActions(body,true);stableFrame();
        auto row=gtk_list_box_get_row_at_index(GTK_LIST_BOX(localList),index);
        if(row)gtk_widget_child_focus(GTK_WIDGET(row),GTK_DIR_TAB_BACKWARD);
    }
    void confirmStop(int index,const char* action){
        if(!pending||formFlow||!canShare||index<1)return;
        const size_t i=3+2*size_t(index-1);
        if(i+1>=snapshot.size()||string(action)!="stop:"+std::to_string(index-1))return;
        formFlow=true;renameIndex=index;
        auto* form=inlineForm(true);
        auto* title=label(form,(string(ui::share::stop.get())+" · "+snapshot[i]).c_str(),"heading");
        gtk_label_set_max_width_chars(GTK_LABEL(title),1);
        gtk_widget_set_hexpand(title,TRUE);
        auto* path=label(form,snapshot[i+1].c_str(),"dim-label");
        gtk_label_set_max_width_chars(GTK_LABEL(path),1);
        label(form,ui::share::stopHint.get());
        auto* actions=adaptive(form,8);gtk_widget_set_halign(GTK_WIDGET(actions),GTK_ALIGN_END);
        auto* back=small(actions,tr("取消","Cancel"),"!back");
        auto* submit=small(actions,ui::share::confirmStop.get(),("!"+string(action)).c_str());
        gtk_widget_add_css_class(submit,"tn-share-danger");
        gtk_label_set_wrap(GTK_LABEL(gtk_button_get_child(GTK_BUTTON(submit))),TRUE);
        auto* keys=gtk_event_controller_key_new();
        g_signal_connect(keys,"key-pressed",G_CALLBACK(+[](GtkEventControllerKey*,guint key,guint,GdkModifierType,gpointer data)->gboolean{
            if(key!=GDK_KEY_Escape)return FALSE;
            static_cast<DrivePane*>(data)->cancelStop();return TRUE;
        }),this);
        gtk_widget_add_controller(formRow,keys);
        gtk_widget_grab_focus(back);
    }
    static bool validName(const char* name){
        const size_t n=strlen(name);
        if(!n||n>128||name[0]==' '||name[n-1]==' ')return false;
        for(const char* p=name;*p;++p)if(!((*p>='a'&&*p<='z')||(*p>='0'&&*p<='9')||*p=='_'||*p==' '||*p=='('||*p==')'))return false;
        return true;
    }
    void chooseDirectory(const string& caption){
        closeForm();enableActions(body,false);if(editing)editActions(true);
        auto* dialog=gtk_file_dialog_new();gtk_file_dialog_set_title(dialog,caption.c_str());
        auto* hold=new std::shared_ptr<DrivePane>(shared_from_this());
        gtk_file_dialog_select_folder(dialog,core->window,cancel,+[](GObject* o,GAsyncResult* r,gpointer data){
            std::unique_ptr<std::shared_ptr<DrivePane>> hold(static_cast<std::shared_ptr<DrivePane>*>(data));auto pane=*hold;
            GError* error=nullptr;auto* folder=gtk_file_dialog_select_folder_finish(GTK_FILE_DIALOG(o),r,&error);
            if(!pane->closed&&pane->pending&&pane->formFlow){
                auto* path=folder?g_file_get_path(folder):nullptr;
                if(path&&g_utf8_validate(path,-1,nullptr))pane->send(path);
                else{
                    if(folder||(error&&!g_error_matches(error,G_IO_ERROR,G_IO_ERROR_CANCELLED)&&!g_error_matches(error,GTK_DIALOG_ERROR,GTK_DIALOG_ERROR_DISMISSED)))
                        pane->core->toast(tr("无法选择本地文件夹。","Could not choose a local folder."),true);
                    pane->send(nullptr);
                }
                g_free(path);
            }
            g_clear_error(&error);g_clear_object(&folder);g_object_unref(o);
        },hold);
    }
    void editForm(bool add,const vector<string>& fields){
        auto* form=inlineForm(!add);
        if(add){
            singleLine(label(form,fields[0].c_str(),"tn-folder-path"),PANGO_ELLIPSIZE_MIDDLE);
            label(form,tr("共享名称","Share name"),"heading");
        }
        auto* line=adaptive(form,6);
        auto* words=add?line:folderIdentity(line);
        entry=gtk_entry_new();gtk_entry_set_max_length(GTK_ENTRY(entry),128);
        gtk_entry_set_placeholder_text(GTK_ENTRY(entry),tr("共享名称","Share name"));
        gtk_accessible_update_property(GTK_ACCESSIBLE(entry),GTK_ACCESSIBLE_PROPERTY_LABEL,tr("共享名称","Share name"),-1);
        gtk_widget_set_hexpand(entry,TRUE);
        gtk_editable_set_width_chars(GTK_EDITABLE(entry),4);gtk_box_append(words,entry);gtk_editable_set_text(GTK_EDITABLE(entry),fields[1].c_str());
        auto* actions=adaptive(line,6);
        gtk_widget_add_css_class(GTK_WIDGET(actions),"tn-share-actions");
        gtk_orientable_set_orientation(GTK_ORIENTABLE(actions),stackActions?GTK_ORIENTATION_VERTICAL:GTK_ORIENTATION_HORIZONTAL);
        gtk_widget_set_valign(GTK_WIDGET(actions),GTK_ALIGN_CENTER);
        gtk_widget_set_halign(GTK_WIDGET(actions),GTK_ALIGN_END);
        if(!add)singleLine(label(words,fields[0].c_str(),"tn-folder-path"),PANGO_ELLIPSIZE_MIDDLE);
        auto* hint=label(add?form:GTK_BOX(body),tr("共享名称：小写英文字母、数字、空格、下划线或括号","Share name: lowercase letters, digits, spaces, underscores or parentheses"),"dim-label");
        if(!add)renameHint=hint;
        if(add)label(form,tr("哪些设备能查看或修改取决于网络管理员设置的权限；本机无法列出所有获准用户。","The network administrator sets who can view or edit this folder. This device cannot list every permitted recipient."),"dim-label");
        small(actions,tr("取消","Cancel"),"!cancel");
        auto* submit=small(actions,add?tr("开始共享","Start sharing"):tr("保存","Save"),"!entry");gtk_widget_add_css_class(submit,"tn-primary");
        g_signal_connect(entry,"changed",G_CALLBACK(+[](GtkEditable* e,gpointer b){
            bool valid=validName(gtk_editable_get_text(e));
            gtk_widget_set_sensitive(GTK_WIDGET(b),valid);
            if(valid)gtk_widget_remove_css_class(GTK_WIDGET(e),"error");
            else gtk_widget_add_css_class(GTK_WIDGET(e),"error");
        }),submit);
        gtk_widget_set_sensitive(submit,validName(gtk_editable_get_text(GTK_EDITABLE(entry))));
        g_signal_connect(entry,"activate",G_CALLBACK(+[](GtkEntry*,gpointer b){
            if(gtk_widget_is_sensitive(GTK_WIDGET(b)))g_signal_emit_by_name(b,"clicked");
        }),submit);
        auto keys=gtk_event_controller_key_new();
        g_signal_connect(keys,"key-pressed",G_CALLBACK(+[](GtkEventControllerKey*,guint key,guint,GdkModifierType,gpointer data)->gboolean{
            if(key!=GDK_KEY_Escape)return FALSE;
            static_cast<DrivePane*>(data)->send(nullptr);return TRUE;
        }),this);
        gtk_widget_add_controller(formRow,keys);
        gtk_widget_grab_focus(entry);
        gtk_editable_select_region(GTK_EDITABLE(entry),0,-1);
    }
    void frame(string line){
        auto split=g_strsplit(line.c_str(),"\t",-1);vector<string> fields;
        for(int i=1;split[i];++i){gsize count=0;auto raw=g_base64_decode(split[i],&count);
            fields.emplace_back(count?(const char*)raw:"",count);g_free(raw);}
        string type=split[0]?split[0]:"";g_strfreev(split);
        bool workspace=type=="workspace"||type=="workspace-local"||type=="workspace-remote";
        if(fields.empty() || (workspace?(fields.size()<3||fields.size()%2!=1):fields.size()>515)){problem(tr("无法读取共享页面。","Invalid sharing page."));return;}
        pending=true;enableActions(body,true);
        if(type=="setup"){canShare=canAccess=false;snapshot.clear();guide();stableFrame();return;}
        if(type=="unavailable"){unavailable(ui::share::permissionsUnknown.get());stableFrame();return;}
        if(workspace){
            const bool share=type!="workspace-remote",access=type!="workspace-local";
            if(!(homeFrame&&canShare==share&&canAccess==access&&snapshot==fields&&gtk_widget_get_first_child(body))){
                canShare=share;canAccess=access;snapshot=std::move(fields);home();
            }
            closeForm();enableActions(body,true);stableFrame();return;
        }
        if(homeFrame&&localList){
            formFlow=true;cancelRetry();
            if(type=="pick-folder"&&fields.size()==1){chooseDirectory(fields[0]);return;}
            if((type=="add-form"||type=="rename-form")&&fields.size()==2){editForm(type=="add-form",fields);return;}
            if(type=="info"&&fields.size()==1){
                auto* form=inlineForm();label(form,fields[0].c_str(),"tn-dot-error");
                auto* actions=GTK_BOX(gtk_box_new(GTK_ORIENTATION_HORIZONTAL,6));
                gtk_widget_set_halign(GTK_WIDGET(actions),GTK_ALIGN_END);gtk_box_append(form,GTK_WIDGET(actions));
                auto* back=small(actions,tr("返回","Back"),"ok");gtk_widget_grab_focus(back);return;
            }
            problem(tr("无法读取共享操作。","Invalid sharing action."));return;
        }
        problem(tr("无法读取共享操作。","Invalid sharing action."));
    }
    void read(){
        if(closed)return;
        auto hold=new std::shared_ptr<DrivePane>(shared_from_this());
        g_data_input_stream_read_line_async(input,G_PRIORITY_DEFAULT,cancel,[](GObject* obj,GAsyncResult* result,gpointer data){
            std::unique_ptr<std::shared_ptr<DrivePane>> keep(static_cast<std::shared_ptr<DrivePane>*>(data));auto self=*keep;
            gsize n=0;GError* e=nullptr;gchar* raw=g_data_input_stream_read_line_finish(G_DATA_INPUT_STREAM(obj),result,&n,&e);
            if(!self->closed && self->input==G_DATA_INPUT_STREAM(obj)){
                if(!raw || n>4*1024*1024)self->problem(e?e->message:tr("共享页面已关闭。","Sharing page closed."));
                else self->frame(string(raw,n));
            }
            g_clear_error(&e);g_free(raw);
        },hold);
    }
    void start(){
        if(closed||!visible())return;
        dropHelper();formFlow=false;if(!stable())loading(ui::share::checking.get());
        GError* e=nullptr;process=g_subprocess_new(GSubprocessFlags(G_SUBPROCESS_FLAGS_STDIN_PIPE|G_SUBPROCESS_FLAGS_STDOUT_PIPE),&e,
                   "/usr/bin/python3",helper.c_str(),nullptr);
        if(!process){problem(e?e->message:"Taildrive");g_clear_error(&e);return;}
        input=g_data_input_stream_new(g_subprocess_get_stdout_pipe(process));read();
    }
    static GtkWidget* create(Core& core,const char* helper){
        auto p=std::make_shared<DrivePane>();auto root=gtk_box_new(GTK_ORIENTATION_VERTICAL,12);p->root=root;p->helper=helper;p->core=&core;p->compact=core.compactLayout;
        p->body=gtk_box_new(GTK_ORIENTATION_VERTICAL,8);gtk_box_append(GTK_BOX(root),p->body);
        p->loading(ui::share::checking.get());
        auto hold=new std::shared_ptr<DrivePane>(p);
        g_object_set_data_full(G_OBJECT(root),"tn-drive",hold,[](gpointer d){auto ref=static_cast<std::shared_ptr<DrivePane>*>(d);(*ref)->stop();delete ref;});
        g_signal_connect(root,"map",G_CALLBACK(+[](GtkWidget*,gpointer data){auto p=static_cast<DrivePane*>(data);p->refresh();p->armRetry();}),p.get());
        g_signal_connect(root,"unmap",G_CALLBACK(+[](GtkWidget*,gpointer data){static_cast<DrivePane*>(data)->hidden();}),p.get());
        return root;
    }
};
