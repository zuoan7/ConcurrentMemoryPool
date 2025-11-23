#pragma once
#include"ThreadCache.h"
#include"PageCache.h"
void* ConcurrentAlloc(size_t size) {
	if (size>MAX_BYTES) {
		size_t alignSize = SizeClass::RoundUp(size);	//先按照页大小对齐
		size_t k = alignSize >> PAGE_SHIFT;				//对齐后算出来需要多少页

		PageCache::GetInstance()->_pageMutex.lock();
		Span* span = PageCache::GetInstance()->NewSpan(k);
		span->_objSize = size; // 统计大于256KB的页
		PageCache::GetInstance()->_pageMutex.unlock();

		void* ptr = (void*)(span->_pageID << PAGE_SHIFT);
		return ptr;
	}
	else {
		if (pTLSThreadCache == nullptr) {
			static ObjectPool<ThreadCache>objPool;

			objPool._poolMtx.lock();
			pTLSThreadCache = objPool.New();
			objPool._poolMtx.unlock();
		}
		return pTLSThreadCache->Allocate(size);
	}
}
void ConcurrentFree(void* ptr) {
	assert(ptr);

	// 通过ptr找到对应的span，因为前面申请空间的
	// 时候已经保证了维护的空间首页地址已经映射过了
	Span* span = PageCache::GetInstance()->MapObjectToSpan(ptr);
	size_t size = span->_objSize; // 通过映射来的span获取ptr所指空间大小

	if (size > MAX_BYTES) {

		PageCache::GetInstance()->_pageMutex.lock();
		PageCache::GetInstance()->ReleaseSpanToPageCache(span);
		PageCache::GetInstance()->_pageMutex.unlock();
	}
	else {
		pTLSThreadCache->Deallocate(ptr, size);
	}
}
