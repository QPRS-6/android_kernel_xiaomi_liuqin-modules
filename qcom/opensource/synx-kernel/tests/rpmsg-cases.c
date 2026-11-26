/* SPDX-License-Identifier: GPL-2.0-only */
static unsigned callbacks;
static int callback_result, private_data;
static u64 received;
static int callback(u32 client,u64 data,void *priv)
{ assert(client==6 && priv==&private_data && readers==1); callbacks++; received=data; return callback_result; }
int main(int argc,char **argv)
{
    assert(argc==2); const char *test=argv[1];
    struct rpmsg_device dev={.ept=&endpoint}, other={.ept=&endpoint};
    const u64 data=UINT64_C(0x123456789abcdef0);
    if (!strcmp(test,"unbound")) {
        assert(ipc_lite_msg_send(6,data,1)==-ENODEV && !sends && !trysends);
        assert(!ipc_lite_rpmsg_probe(&dev)); dev.ept=NULL;
        assert(ipc_lite_msg_send(6,data,1)==-ENODEV && !sends);
    } else if (!strcmp(test,"destination")) {
        assert(!ipc_lite_rpmsg_probe(&dev));
        assert(ipc_lite_msg_send(5,data,1)==-EINVAL && !sends);
        assert(!ipc_lite_msg_send(6,data,1) && sends==1 && sent==data);
    } else if (!strcmp(test,"send-errno")) {
        assert(!ipc_lite_rpmsg_probe(&dev));
        const int errors[]={-ENODEV,-EAGAIN,-ENOMEM,-EIO,-ERESTART};
        for (unsigned i=0;i<sizeof(errors)/sizeof(*errors);i++) {
            send_result=errors[i]; assert(ipc_lite_msg_send(6,data,1)==errors[i]);
        }
        assert(sends==5 && !trysends);
    } else if (!strcmp(test,"try-send")) {
        assert(!ipc_lite_rpmsg_probe(&dev)); send_result=-EAGAIN;
        assert(ipc_lite_msg_send(6,data,0)==-EAGAIN && trysends==1 && !sends);
    } else if (!strcmp(test,"remove")) {
        assert(!ipc_lite_rpmsg_probe(&dev)); assert(ipc_lite_rpmsg_probe(&other)==-EBUSY);
        ipc_lite_rpmsg_remove(&other); assert(!ipc_lite_msg_send(6,data,1));
        ipc_lite_rpmsg_remove(&dev); assert(ipc_lite_msg_send(6,data,1)==-ENODEV && sends==1);
        assert(!ipc_lite_rpmsg_probe(&other));
    } else if (!strcmp(test,"callback-register")) {
        assert(ipc_lite_register_client(NULL,&private_data)==-EINVAL);
        fail_allocation=true; assert(ipc_lite_register_client(callback,&private_data)==-ENOMEM);
        fail_allocation=false; assert(!ipc_lite_register_client(callback,&private_data));
        assert(ipc_lite_register_client(callback,&private_data)==-EBUSY && allocations==1);
    } else if (!strcmp(test,"callback-length")) {
        assert(!ipc_lite_register_client(callback,&private_data));
        for (int n=0;n<=16;n++) if (n!=8) assert(ipc_lite_rpmsg_callback(&dev,(void *)&data,n,NULL,0)==-EMSGSIZE);
        assert(ipc_lite_rpmsg_callback(&dev,NULL,8,NULL,0)==-EMSGSIZE && !callbacks);
    } else if (!strcmp(test,"callback-unaligned")) {
        assert(!ipc_lite_register_client(callback,&private_data));
        unsigned char bytes[9]; memcpy(bytes+1,&data,8);
        assert(!ipc_lite_rpmsg_callback(&dev,bytes+1,8,NULL,0) && callbacks==1 && received==data && !readers);
    } else if (!strcmp(test,"callback-errno")) {
        assert(!ipc_lite_register_client(callback,&private_data)); callback_result=-ENOMEM;
        assert(ipc_lite_rpmsg_callback(&dev,(void *)&data,8,NULL,0)==-ENOMEM && callbacks==1 && !readers);
    } else if (!strcmp(test,"unregister-auth")) {
        assert(!ipc_lite_register_client(callback,&private_data));
        assert(ipc_lite_unregister_client(callback,NULL)==-EINVAL && !sync_calls);
        assert(ipc_lite_unregister_client(NULL,&private_data)==-EINVAL && ipc_client);
    } else if (!strcmp(test,"unregister-quiesce")) {
        assert(!ipc_lite_register_client(callback,&private_data));
        assert(!ipc_lite_rpmsg_callback(&dev,(void *)&data,8,NULL,0));
        assert(!ipc_lite_unregister_client(callback,&private_data) && sync_calls==1 && !allocations);
        assert(ipc_lite_rpmsg_callback(&dev,(void *)&data,8,NULL,0)==-ENODEV && callbacks==1);
    } else abort();
    if (ipc_client) assert(!ipc_lite_unregister_client(callback,&private_data));
    assert(!allocations && !readers && !ipc_channel_lock.held && !ipc_client_lock.held);
    puts("ok"); return 0;
}
