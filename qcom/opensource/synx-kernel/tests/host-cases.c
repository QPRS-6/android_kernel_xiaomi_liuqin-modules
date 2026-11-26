/* SPDX-License-Identifier: GPL-2.0-only */
/* Deterministic contract witnesses, not a model of firmware or kernel runtime. */
static struct synx_device device;
static struct synx_session producer, consumer;
static s32 handle, imported;
static u32 key;
static unsigned callbacks, cancellations, callback_status;
static int token;

static void notify(s32 h, int status, void *data)
{ assert(h == handle || h == imported); assert(data == &token); callbacks++; callback_status = status; }
static void cancelled(s32 h, int status, void *data)
{ assert(h == handle && status == SYNX_CALLBACK_RESULT_CANCELED && data == &token); cancellations++; }
static void start(void)
{
    synx_dev = &device;
    mutex_init(&device.dev_table_lock); mutex_init(&device.vtbl_lock); mutex_init(&device.error_lock);
    INIT_LIST_HEAD(&device.error_list); device.work_queue = &host_queue; set_bit(0, device.bitmap);
    synx_util_init_table();
    struct synx_initialization_params p = { .name = "producer" };
    assert(!synx_initialize(&producer, &p)); p.name = "consumer";
    assert(!synx_initialize(&consumer, &p));
    struct synx_create_params c = { .h_synx = &handle, .name = "real-native-fence" };
    assert(!synx_create(producer, &c));
    assert(synx_util_get_object_type(device.client_table[synx_util_client_index(producer.client_id)].client->synx_table[synx_util_handle_index(handle)].synx_obj)==0);
}
static void export_local(void)
{
    struct synx_export_params p = { .h_synx = handle, .secure_key = &key };
    assert(!synx_export(producer, &p) && key);
}
static int import_key(s32 h, u32 k)
{
    struct synx_import_params p = { .h_synx = h, .secure_key = k, .new_h_synx = &imported };
    return synx_import(consumer, &p);
}
static struct synx_handle_coredata *producer_row(void)
{ return &device.client_table[synx_util_client_index(producer.client_id)].client->synx_table[synx_util_handle_index(handle)]; }
static void finish(void)
{
    for (unsigned i = 1; i < SYNX_MAX_CLIENTS; i++) {
        struct synx_client *client = device.client_table[i].client;
        if (client && !client->closing) assert(!synx_uninitialize((struct synx_session){ client->id }));
    }
    drain_work(); synx_util_clear_tables(); drain_work();
    assert(!module_refs && !live_allocs && !queued);
}
int main(int argc, char **argv)
{
    assert(argc == 2); const char *test = argv[1]; start();
    if (!strcmp(test,"session-validation")) {
        struct synx_session bad = { producer.client_id ^ 0x100 };
        assert(!synx_get_client(bad)); assert(!synx_get_client((struct synx_session){0}));
        assert(synx_wait(bad,handle,1)==-EINVAL);
        struct synx_client *c=synx_get_client(producer); assert(c); synx_put_client(c);
    } else if (!strcmp(test,"handle-validation")) {
        struct synx_client *c=synx_get_client(producer); assert(c);
        assert(!synx_util_acquire_handle(c, handle ^ 0x100));
        assert(!synx_util_acquire_handle(c,0)); synx_put_client(c);
        assert(synx_release(producer,handle ^ 0x100)==-EINVAL);
        assert(!synx_release(producer,handle)); assert(synx_release(producer,handle)==-EINVAL);
        assert(synx_signal(consumer,handle,2)==-EINVAL);
    } else if (!strcmp(test,"export-key")) {
        export_local(); assert(key==producer_row()->key && kref_read(&producer_row()->import_refcount)==1);
        u32 first=key; export_local(); assert(key==first && kref_read(&producer_row()->import_refcount)==2);
    } else if (!strcmp(test,"wrong-key") || !strcmp(test,"zero-key") || !strcmp(test,"stale-import")) {
        export_local(); imported=0x123456;
        s32 h=!strcmp(test,"stale-import") ? handle ^ 0x100 : handle;
        u32 k=!strcmp(test,"wrong-key") ? key ^ 0x80000000U : !strcmp(test,"zero-key") ? 0 : key;
        assert(import_key(h,k)==-EINVAL && imported==0x123456);
        assert(kref_read(&producer_row()->import_refcount)==1);
        assert(!import_key(handle,key));
    } else if (!strcmp(test,"unexported-import")) {
        assert(import_key(handle,producer_row()->key)==-EINVAL);
    } else if (!strcmp(test,"import-once")) {
        export_local(); assert(!import_key(handle,key)); s32 keep=imported;
        assert(import_key(handle,key)==-EINVAL && imported==keep);
        assert(!synx_release(consumer,keep));
    } else if (!strcmp(test,"import-pending-release")) {
        export_local(); assert(!synx_release(producer,handle));
        assert(producer_row()->synx_obj && !producer_row()->rel_count);
        assert(!import_key(handle,key)); assert(!producer_row()->synx_obj);
        assert(!synx_signal(consumer,imported,SYNX_STATE_SIGNALED_SUCCESS));
        assert(!synx_wait(consumer,imported,10));
    } else if (!strcmp(test,"cross-client-sharing")) {
        export_local(); struct dma_fence *first=synx_get_fence(producer,handle); assert(first);
        assert(!import_key(handle,key)); struct dma_fence *second=synx_get_fence(consumer,imported);
        assert(first==second); assert(!synx_signal(producer,handle,SYNX_STATE_SIGNALED_CANCEL));
        assert(synx_wait(consumer,imported,10)==SYNX_STATE_SIGNALED_CANCEL);
        dma_fence_put(first); dma_fence_put(second);
    } else if (!strcmp(test,"create-allocation-failure")) {
        unsigned live=live_allocs, refs=module_refs;
        for (unsigned step=1; step<=2; step++) {
            s32 h=7; struct synx_create_params p={.h_synx=&h}; fail_alloc_at=alloc_calls+step;
            assert(synx_create(producer,&p)==-ENOMEM && h==7); fail_alloc_at=0;
            assert(live_allocs==live && module_refs==refs);
        }
    } else if (!strcmp(test,"import-handle-exhaustion")) {
        export_local(); struct synx_client *c=synx_get_client(consumer); assert(c);
        memset(c->bitmap,0xff,sizeof(c->bitmap)); imported=17;
        unsigned refs=kref_read(&producer_row()->synx_obj->refcount);
        assert(import_key(handle,key)==-ENOMEM && imported==17);
        assert(kref_read(&producer_row()->synx_obj->refcount)==refs);
        memset(c->bitmap,0,sizeof(c->bitmap)); set_bit(0,c->bitmap); synx_put_client(c);
    } else if (!strcmp(test,"wait-timeout")) {
        assert(synx_wait(producer,handle,1234)==-ETIMEDOUT && wait_calls==1 && waited_jiffies==1234);
    } else if (!strcmp(test,"wait-negative")) {
        injected_wait=-EINTR; assert(synx_wait(producer,handle,100)==-EINTR && wait_calls==1);
    } else if (!strcmp(test,"wait-success") || !strcmp(test,"wait-error") || !strcmp(test,"wait-cancel")) {
        u32 state=!strcmp(test,"wait-success") ? 2 : !strcmp(test,"wait-error") ? 3 : 4;
        assert(!synx_signal(producer,handle,state)); assert(synx_wait(producer,handle,0)==(state==2 ? 0 : (int)state));
        assert(synx_get_status(producer,handle)==(int)state && wait_calls==1);
    } else if (!strcmp(test,"signal-invalid")) {
        const u32 invalid[]={0,1,4096,UINT_MAX};
        for (unsigned i=0;i<ARRAY_SIZE(invalid);i++) assert(synx_signal(producer,handle,invalid[i])==-EINVAL);
        assert(synx_get_status(producer,handle)==SYNX_STATE_ACTIVE);
    } else if (!strcmp(test,"signal-already")) {
        assert(!synx_signal(producer,handle,2)); assert(synx_signal(producer,handle,2)==-EALREADY);
        assert(synx_signal(producer,handle,3)==-EALREADY && synx_get_status(producer,handle)==2);
    } else if (!strcmp(test,"signal-callback")) {
        assert(!synx_register_callback(producer,handle,notify,&token));
        assert(!synx_signal(producer,handle,3)); assert(!callbacks); drain_work();
        assert(callbacks==1 && callback_status==3);
    } else if (!strcmp(test,"cancel-callback") || !strcmp(test,"cancel-no-callback")) {
        assert(!synx_register_callback(producer,handle,notify,&token));
        bool ack=!strcmp(test,"cancel-callback");
        assert(!synx_deregister_callback(producer,handle,notify,&token,ack ? cancelled : NULL));
        drain_work(); assert(!callbacks && cancellations==(unsigned)ack);
        assert(!synx_signal(producer,handle,2)); drain_work(); assert(!callbacks);
    } else if (!strcmp(test,"cancel-invalid")) {
        assert(synx_register_callback(producer,handle,NULL,&token)==-EINVAL);
        assert(synx_deregister_callback(producer,handle,notify,&token,NULL)==-EINVAL);
        assert(!synx_register_callback(producer,handle,notify,&token));
        assert(!synx_signal(producer,handle,2));
        assert(synx_deregister_callback(producer,handle,notify,&token,NULL)==-EINVAL);
        drain_work(); assert(callbacks==1);
    } else if (!strcmp(test,"fence-get-reference")) {
        struct dma_fence *f=synx_get_fence(producer,handle); assert(f && kref_read(&f->refcount)==2);
        assert(!synx_release(producer,handle)); assert(kref_read(&f->refcount)==1 && !f->signaled);
        dma_fence_put(f);
    } else if (!strcmp(test,"external-dma-callback")) {
        assert(!synx_register_callback(producer,handle,notify,&token));
        struct dma_fence *f=synx_get_fence(producer,handle);
        spin_lock_bh(f->lock); dma_fence_set_error(f,-SYNX_STATE_SIGNALED_CANCEL);
        assert(!dma_fence_signal_locked(f)); spin_unlock_bh(f->lock);
        drain_work(); assert(callbacks==1 && callback_status==4); dma_fence_put(f);
    } else if (!strcmp(test,"global-ipc-failure")) {
        struct synx_export_params p={.h_synx=handle,.secure_key=&key,.type=SYNX_FLAG_GLOBAL_FENCE};
        assert(!synx_export(producer,&p)); ipc_result=-ENODEV;
        assert(!synx_signal(producer,handle,2)); drain_work();
        assert(ipc_calls==1 && ipc_last==((u64)key<<32 | 2));
        /* API queues IPC asynchronously: delivery failure is not success evidence. */
        assert(ipc_result==-ENODEV && synx_get_status(producer,handle)==2);
    } else if (!strcmp(test,"global-allocation-failure")) {
        struct synx_export_params p={.h_synx=handle,.secure_key=&key,.type=SYNX_FLAG_GLOBAL_FENCE};
        assert(!synx_export(producer,&p)); assert(!synx_register_callback(producer,handle,notify,&token));
        fail_alloc_at=alloc_calls+1;
        assert(synx_signal(producer,handle,2)==-ENOMEM); fail_alloc_at=0; drain_work();
        assert(callbacks==1 && callback_status==2 && !ipc_calls);
    } else if (!strcmp(test,"ipc-invalid-status")) {
        assert(synx_ipc_callback(6,((u64)3<<32)|1,NULL)==-EINVAL);
        assert(synx_ipc_callback(6,((u64)3<<32)|4096,NULL)==-EINVAL);
        assert(synx_ipc_callback(6,2,NULL)==-EINVAL);
        assert(synx_ipc_callback(5,((u64)3<<32)|2,NULL)==-EINVAL && !queued);
    } else if (!strcmp(test,"duplicate-uninitialize")) {
        assert(!synx_uninitialize(producer)); assert(synx_uninitialize(producer)==-EINVAL);
        drain_work(); assert(synx_uninitialize(producer)==-EINVAL);
    } else if (!strcmp(test,"cleanup-outstanding")) {
        export_local(); assert(!synx_addrefcount(producer,handle,3));
        assert(!synx_register_callback(producer,handle,notify,&token));
    } else if (!strcmp(test,"callback-release-reclaims")) {
        assert(!synx_register_callback(producer,handle,notify,&token));
        struct synx_client *c=synx_get_client(producer); assert(c);
        assert(find_first_zero_bit(c->cb_bitmap,SYNX_MAX_OBJS)==2);
        assert(!synx_release(producer,handle));
        assert(find_first_zero_bit(c->cb_bitmap,SYNX_MAX_OBJS)==1); synx_put_client(c);
    } else { fprintf(stderr,"unknown test: %s\n",test); abort(); }
    finish(); puts("ok"); return 0;
}
