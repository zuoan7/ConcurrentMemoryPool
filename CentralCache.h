#pragma once
#include"Common.h"

class CentralCache {
public:
	static CentralCache* GetInstance() {
		return &_sInst;
	}
	size_t FetchRangeObj(void*& start,void*& end,size_t batchNum,size_t size);		//cc从自己的_spanLists中为tc提供所需块空间
	/*start和end表示cc提供的空间的开始结尾，输出型参数
	n表示tc需要多少块size大小的空间
	size表示tc需要的单块空间大小
	返回值就是cc实际提供的大小
	*/
	Span* GetOneSpan(SpanList& list, size_t size);	//获取一个管理空间不为空的span
	void ReleaseListToSpans(void* start,size_t size);	//将tc还回来的多块空间放到span中
private:
	CentralCache(){}
	CentralCache(const CentralCache& copy) = delete;
	CentralCache& operator=(const CentralCache& copy) = delete;
private:
	SpanList _spanLists[FREE_LIST_NUM];			//哈希桶中挂的是一个一个Span
	static CentralCache _sInst;
};

