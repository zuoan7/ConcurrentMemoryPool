#include"PageCache.h"
PageCache PageCache::_sInst;
Span* PageCache::NewSpan(size_t k) {
	assert(k > 0);
	//单次申请页数超过128向os申请
	if (k > PAGE_NUM - 1)
	{
		void* ptr = SystemAlloc(k); // ֱ向os申请
		//Span* span = new Span; //		开辟一个新span用来管理空间
		Span* span = _spanPool.New(); // 改用定长内存池为span开辟空间

		span->_pageID = ((PageID)ptr >> PAGE_SHIFT); // 地址右移得到页号
		span->_n = k; // 申请了多少页

		// 哈希表记录span与页号的映射
		_idSpanMap.set(span->_pageID,span);

		return span;
	}

	//_spanLists中还有挂着k页的span
	if (!_spanLists[k].Empty()) {
		Span* span=_spanLists[k].PopFront();

		//记录页号与span
		for (PageID i = 0; i < span->_n; i++) {
			_idSpanMap.set(span->_pageID + i,span);
		}
		return span;
	}
	//没有对应页数的span，选页数多的span进行切分
	for (int i = k + 1; i < PAGE_NUM; i++) {
		if (!_spanLists[i].Empty()) {	//第k+i个span非空，分成一个kSpan和nSpan(有n-k页)
			Span* nSpan = _spanLists[i].PopFront();
			//Span* kSpan = new Span;					
			Span* kSpan = _spanPool.New();				//定长内存池代替new

			//分割出k页挂到kSpan
			kSpan->_pageID = nSpan->_pageID;
			kSpan->_n = k;
			//处理nSpan
			nSpan->_pageID += k;
			nSpan->_n -= k;
			//把nSpan挂回
			_spanLists[nSpan->_n].PushFront(nSpan);

			//在基数树中记录nSpan的起始页映射
			_idSpanMap.set(nSpan->_pageID,nSpan);
			_idSpanMap.set(nSpan->_pageID + nSpan->_n - 1,nSpan);

			for (PageID i = 0; i < kSpan->_n; i++) {
				_idSpanMap.set(kSpan->_pageID + i,kSpan);	//记录kSpan的映射
			}

			return kSpan;
		}
	}
	//_spanLists中没有大于k页的span，向系统申请128页
	void* ptr = SystemAlloc(PAGE_NUM-1);
	//Span* bigSpan = new Span;
	Span* bigSpan = _spanPool.New();	//为新申请的128页配备对应span

	bigSpan->_pageID = ((PageID)ptr) >> PAGE_SHIFT;//内存地址右移页大小位，得到页号
	bigSpan->_n = PAGE_NUM - 1;						//记录新页数
	_spanLists[PAGE_NUM - 1].PushFront(bigSpan);
	return NewSpan(k);
}
Span* PageCache::MapObjectToSpan(void* obj) {		//ͨ页号与span之间的映射
	PageID id = ((PageID)obj) >> PAGE_SHIFT;		//ͨ地址右移得到页号

	//std::unique_lock<std::mutex>lc(_pageMutex);   //这里用了基层树，不需要加锁了

	auto ret = _idSpanMap.get(id);					//ret是一个void*指向obj页所属的span
	if (ret !=nullptr)
		return (Span*)ret;
	else {
		assert(false);
		return nullptr;
	}


}
void PageCache::ReleaseSpanToPageCache(Span* span) {
	
	//归还的页数超过128，直接交给os
	if (span->_n > PAGE_NUM - 1) {
		void* ptr = (void*)(span->_pageID << PAGE_SHIFT);
		SystemFree(ptr);
		_spanPool.Delete(span);
		return;
	}

	//向左合并
	while (1) {
		PageID leftID = span->_pageID - 1;
		auto ret = _idSpanMap.get(leftID);
		//没有相邻span
		if (ret == nullptr)
			break;

		Span* leftSpan = (Span*)ret;
		//相邻span在CentralCache
		if (leftSpan->_isUse)
			break;

		//合并后页数超过128
		if (leftSpan->_n + span->_n > PAGE_NUM-1)
			break;

		//当前span与相邻span合并
		span->_pageID = leftSpan->_pageID;
		span->_n += leftSpan->_n;
		_spanLists[leftSpan->_n].Erase(leftSpan);//从哈希桶中把要合并的span摘下来

		//delete leftSpan;
		_spanPool.Delete(leftSpan);
	}
	//向右合并
	while (1) {
		PageID rightID = span->_pageID + span->_n;
		auto ret = _idSpanMap.get(rightID);
		
		if (ret == nullptr)
			break;

		//已经在CentralCache中
		Span* rightSpan = (Span*)ret;
		if (rightSpan->_isUse)
			break;

		//合并后超过128块
		if (rightSpan->_n + span->_n > PAGE_NUM-1)
			break;
		
		//当前span与右侧span合并
		span->_n += rightSpan->_n;
		_spanLists[rightSpan->_n].Erase(rightSpan);
		//delete rightSpan;
		_spanPool.Delete(rightSpan);
	}
	//合并完成，当前span挂到对应桶中
	_spanLists[span->_n].PushFront(span);
	span->_isUse = false;			//从CentralCache中返回的span，未分配

	//在基数树中更新合并后span的起始页号
	_idSpanMap.set(span->_pageID,span);
	_idSpanMap.set(span->_pageID + span->_n - 1,span);
}