#pragma once
#include"Common.h"
class ThreadCache {
public:
	void* Allocate(size_t size);		//线程申请size大小空间
	void Deallocate(void* obj, size_t size);		//回收线程中大小为size的obj的空间
	void* FetchFromCentralCache(size_t index, size_t alignSize);	//ThreadCache中空间不足时，向CentralCache申请
	void ListTooLong(FreeList& list, size_t size);	//向CentralCache归还空间
private:
	FreeList _freeLists[FREE_LIST_NUM];
};
//TLS的全局对象指针，这样每个线程都能有一个独立的全局对象
static _declspec(thread)ThreadCache* pTLSThreadCache = nullptr;
