#include"CentralCache.h"
#include"ThreadCache.h"
#include"PageCache.h"
CentralCache CentralCache::_sInst;

size_t CentralCache::FetchRangeObj(void*& start,void*& end,size_t batchNum,size_t size) {//CentalCache从管理空间非空的span中拿出一段batchNum个size大小的空间
	size_t index = SizeClass::Index(size);
	_spanLists[index]._mtx.lock();

	Span* span = GetOneSpan(_spanLists[index], size);//获取一个管理空间非空的span
	assert(span);
	assert(span->_freeList);

	start = end = span->_freeList;
	size_t actualNum = 1;	//实际获得的块数

	size_t i = 0;
	while (i < batchNum - 1 && ObjNext(end) != nullptr) {//在end不为空的前提下，end往前走batchNum-1步，即可获得batchNum块
		++actualNum;
		++i;
		end = ObjNext(end);
	}

	span->_freeList = ObjNext(end);	//调整原来Span的_freeList
	span->_usecount += actualNum;		//给tc分配了多少usecount就加多少

	ObjNext(end) = nullptr;			//返回的空间与原来链上的空间断开
	
	_spanLists[index]._mtx.unlock();

	return actualNum;
}
Span* CentralCache::GetOneSpan(SpanList& list, size_t size) {
	Span* it = list.Begin();
	while (it != list.End()) {
		if (it->_freeList != nullptr)	//找到管理空间非空的span
			return it;
		it = it->_next;
	}

	list._mtx.unlock();		//暂时解掉cc桶的锁，让其他想要归还span的线程可以占用

	size_t k = SizeClass::NumMovePage(size);			//没找到对应的span，向pc申请
	PageCache::GetInstance()->_pageMutex.lock();		//加锁，互斥访问PageCache
	Span* span = PageCache::GetInstance()->NewSpan(k);//调用NewSpan获取一个全新span
	span->_isUse = true;
	span->_objSize = size;
	PageCache::GetInstance()->_pageMutex.unlock();
	char* start = (char*)(span->_pageID << PAGE_SHIFT);//这里根据页号和页大小找到内存
	char* end = (char*)(start + (span->_n << PAGE_SHIFT));
	//开始切分span管理的空间
	span->_freeList = start;
	void* tail = start;
	start += size;

	while (start < end) {			//把得到的页按size分块后尾插回span的空闲链表
		ObjNext(tail) = start;
		tail = start;
		start += size;
	}
	ObjNext(tail) = nullptr;
	list._mtx.lock();		//挂回之前先加锁
	list.PushFront(span);	//切好span以后需要把span挂到cc对应下标的桶里
	return span;
}
void CentralCache::ReleaseListToSpans(void* start, size_t size) {	//将ThreadCache还回来的多块空间放到span中
	size_t index = SizeClass::Index(size);		//先通过size找到对应的桶在哪里；
	
	_spanLists[index]._mtx.lock();
	//遍历start，将各个块放到对应页的span所管理的free_list当中
	while (start) {
		void* next = ObjNext(start);
		Span* span = PageCache::GetInstance()->MapObjectToSpan(start);		//找到对应span
		ObjNext(start) = span->_freeList;		//挂到对应span的_freeList当中
		span->_freeList = start;

		span->_usecount--;			//还回了一块空间，对应span的_usecount减一
		if (span->_usecount == 0) {		//这个span的所有页都还回来了，交给pc处理
			//将这个span交给pc管理
			//先将span从cc中去掉
			_spanLists[index].Erase(span);
			span->_freeList = nullptr;						//这里span指向的_freeList的块已经全部还回来，后续回收只需要通过span中的PageID和_n就可以正确处理这些块
			span->_prev = nullptr;
			span->_next = nullptr;

			_spanLists[index]._mtx.unlock();				//接下来要访问PageCache中的函数，暂时不会访问到CentralCache,所以先解锁

			PageCache::GetInstance()->_pageMutex.lock();	//访问PageCache中的哈希桶需要加锁
			PageCache::GetInstance()->ReleaseSpanToPageCache(span);//把使用块数为0的span还给页缓存
			PageCache::GetInstance()->_pageMutex.unlock();

			_spanLists[index]._mtx.lock();					//重新获取对CentalCache中index哈希桶的访问锁
		}

		start = next;
	}

	_spanLists[index]._mtx.unlock();

}