/* Shared sized-parcelable boundaries for pinned Composer wire codecs. */
static binder_status_t write_sized_begin(AParcel *out,int32_t *start){*start=AParcel_getDataPosition(out);return AParcel_writeInt32(out,0);}
static binder_status_t write_sized_end(AParcel *out,int32_t start){int32_t end=AParcel_getDataPosition(out);binder_status_t status=AParcel_setDataPosition(out,start);if(!status)status=AParcel_writeInt32(out,end-start);if(!status)status=AParcel_setDataPosition(out,end);return status;}
