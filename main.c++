#include <algorithm>
#include <chrono>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include <stdio.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>

using namespace std;

#define THREADCOUNT 16
#define PAGESIZE 4*1024*1024


const int kBRCMapHashSize = 512;	
const int kBRCMapMaxCollisions = 8;	

struct BRCMapNode{
	const char* city;
	long min;
	long max;
	long count;
	long long total;
	unsigned long secondaryHash;
};

class BRCMap {
public:
	BRCMap() : mMap{0}, mMapKeyCount{0} {
		mNodes = new BRCMapNode[kBRCMapHashSize * kBRCMapMaxCollisions];
		for(long n = 0; n < kBRCMapHashSize; n++) {
			mMap[n] = mNodes + (n*kBRCMapMaxCollisions);
		}
	}

	~BRCMap() {
		delete[] mNodes;
	}

	BRCMapNode* get(const char* city) {
		unsigned long sh;
		unsigned long h = hash(city, &sh);

		if(mMapKeyCount[h] > 0) {
			for(int i = 0; i < mMapKeyCount[h]; i++) {
				if(mMap[h][i].secondaryHash == sh) {
					return &mMap[h][i];
				}
			}
		}
		return NULL;
	}

	BRCMapNode* get_or_create(const char* city, unsigned long h, unsigned long sh) {
		if(mMapKeyCount[h] > 0) {
			for(int i = 0; i < mMapKeyCount[h]; i++) {
				if(mMap[h][i].secondaryHash == sh) {
					return &mMap[h][i];
				}
			}
		}

		mMapKeyCount[h]++;
		if(mMapKeyCount[h] >= kBRCMapMaxCollisions) {
			cout << "Map ERROR, maximum collision reach for hash:" << h << "  for city:" << city << std::endl;
			return NULL; 
		}

		mMap[h][mMapKeyCount[h]-1].city = city;
		mMap[h][mMapKeyCount[h]-1].min = 1000000;
		mMap[h][mMapKeyCount[h]-1].max = -1000000;
		mMap[h][mMapKeyCount[h]-1].total = 0;
		mMap[h][mMapKeyCount[h]-1].count = 0;
		mMap[h][mMapKeyCount[h]-1].secondaryHash = sh;
		
		return &mMap[h][mMapKeyCount[h]-1];
	}

	long maxCollisions() {
		long collisions = 0;

		for(int i = 0; i < kBRCMapHashSize; i++){
			if(mMapKeyCount[i] > collisions) {
				collisions = mMapKeyCount[i];
			}
		}

		return collisions;
	}

	string stringFromSemicolonTerminated(const char* city) {
		char work[255];
		char c;
		int idx = 0;

		while(true) {
			c = city[idx];
			if(c == ';') {
				work[idx] = 0;
				break;
			} else {
				work[idx] = c;
			}
			idx++;
		}
		return work;
	}

	vector<string>* getkeys() {
		vector<string>* res = new vector<string>();

		for(int i = 0; i < kBRCMapHashSize; i++){
			for(int k = 0; k < mMapKeyCount[i]; k++) {
				res->push_back(stringFromSemicolonTerminated(mMap[i][k].city));
			}
		}

		sort(res->begin(), res->end());

		return res;
	}

	void merge(BRCMap& bmap) {
		for(int i = 0; i < kBRCMapHashSize; i++){
			for(int k = 0; k < bmap.mMapKeyCount[i]; k++) {
				
				unsigned long bsechash = bmap.mMap[i][k].secondaryHash;
				bool found = false;

				for(int h = 0; h < mMapKeyCount[i]; h++) {
					if(mMap[i][h].secondaryHash == bsechash) {
						found = true;

						mMap[i][h].count += bmap.mMap[i][k].count;
						mMap[i][h].total += bmap.mMap[i][k].total;

						if(bmap.mMap[i][k].min < mMap[i][h].min) {
							mMap[i][h].min = bmap.mMap[i][k].min;
						}

						if(bmap.mMap[i][k].max > mMap[i][h].max) {
							mMap[i][h].max = bmap.mMap[i][k].max;
						}

						break;
					}
				}

				if(!found) {
					int h = mMapKeyCount[i];
					mMapKeyCount[i]++;
					mMap[i][h].city = bmap.mMap[i][h].city;
					mMap[i][h].count = bmap.mMap[i][k].count;
					mMap[i][h].total = bmap.mMap[i][k].total;
					mMap[i][h].min = bmap.mMap[i][k].min;
					mMap[i][h].max = bmap.mMap[i][k].max;
					mMap[i][h].secondaryHash = bmap.mMap[i][k].secondaryHash;
				}
			}
		}
	}

	void printkeys() {
		vector<string>* keys = getkeys();

		for (string city : *keys) {
			std::cout << city << " ";
		}
		cout << std::endl;
	}


protected:
	unsigned long hash(const char*str, unsigned long* fullHash) {	
		unsigned long h = 14695981039346656037ul;
		while(*str) {
			h ^= (unsigned char)(*str++);
			h *= 1099511628211ul;
		}

		if(fullHash != NULL) {
			*fullHash = h;
		}

		return h % kBRCMapHashSize;
	}

private:
	BRCMapNode* mMap[kBRCMapHashSize];
	long mMapKeyCount[kBRCMapHashSize];
	BRCMapNode* mNodes;
};


//=================================================================================================
//=================================================================================================


void threadWorker(int id, char* data, size_t size, BRCMap* map) {
	BRCMapNode* node;

	unsigned long blockSize = (size / THREADCOUNT) + 1;
	unsigned long blockSizeLast = size - ((THREADCOUNT-1) * blockSize);
	unsigned long blockSizeCurrent = blockSize;
	if(id == THREADCOUNT-1) {
		blockSizeCurrent = blockSizeLast;
	}

	// working variables
	char c;
	bool started = id==0 ? true : false;
	bool working = true;

	bool inCity = true;
	char* city = NULL;
	unsigned long hash = 14695981039346656037ul;

	bool isNegatif = false;
	long long temperature = 0;

	unsigned long startIdx = id*blockSize;
	unsigned long idx = startIdx;

	unsigned long yc = 0;

	while(working) {
		// On a new thread, start a the next new line
		if(!started) {
			c = data[idx++];
			if(c == '\n') {
				started = true;
			}
			continue;
		}

		c = data[idx++];

		if(inCity) {
			if(c == ';') {
				inCity = false;
			} else {
				if(city == NULL) {
					city = data + idx - 1;
				}
				hash ^= (unsigned char)c;
				hash *= 1099511628211ul;
			}
		} else {
			if(c == '-') {
				isNegatif = true;
			} else if (c == '.') {
				// do nothing
			} else if (c>='0' && c<='9') {
				temperature *= 10;
				temperature += c - '0';
			} 
			
			// finish the city/values if ready
			// new line or last char in the file
			if(	c == '\n' || 
				(id==(THREADCOUNT-1) && (idx==size-1))
			  ) {

				if(isNegatif) {
					temperature *= -1;
				} 

				// add city and number into dict
				node = map->get_or_create(city, hash%kBRCMapHashSize, hash);

				node->count++;
				node->total += temperature;
				
				if(temperature < node->min) {
					node->min = temperature;
				}

				if(temperature > node->max) {
					node->max = temperature;
				}

				if( (idx > id*blockSize+blockSizeCurrent) || 
				(id==(THREADCOUNT-1) && (idx==size-1)) ) {
					// this thread is done
					// cout << id << "   thread done. yeld count: " << yc << std::endl;
					working = false;
					break;
				}

				city = NULL;
				temperature = 0;
				isNegatif = false;
				inCity = true;
				hash = 14695981039346656037ul;
			}
		}
	}
}


//=================================================================================================
//=================================================================================================


int main(int /*argc*/, char** /*argv[]*/) {
	auto start = chrono::high_resolution_clock::now();

	const string filepath = "/mnt/ramdrive/1brc.txt";

	int fd = open(filepath.c_str(), O_RDONLY);
	struct stat st;
	fstat(fd, &st);
	size_t size = st.st_size;

	posix_fadvise(fd, 0, size, POSIX_FADV_WILLNEED);

	char* data = (char*)mmap(NULL, size, PROT_READ, MAP_SHARED, fd, 0);
	madvise(data, size, MADV_WILLNEED | MADV_POPULATE_READ | MADV_DONTDUMP);


	// Start worker threads
	BRCMap maps[THREADCOUNT];
	vector<thread> threads;
	for(int i = 0; i < THREADCOUNT; i++) {
		threads.emplace_back(threadWorker, i, data, size, &maps[i]);
	}

	for(thread& t : threads) {
		t.join();
	}

	auto tparse = chrono::high_resolution_clock::now();



	// // check hash of the file:
	// unsigned long long hash = 14695981039346656037ul;
	// for(unsigned long i = 0; i < size; i++) {
	// 	hash ^= (unsigned char)data[i];
	// 	hash *= 1099511628211ul;
	// }
	// cout << "Final hash of the input file: " << hash << std::endl;
	// cout << "                It should be: 11242448686111736077" << std::endl;


	for(int t = 1; t < THREADCOUNT; t++) {
		maps[0].merge(maps[t]);
	}

	vector<string>* keys = maps[0].getkeys();
	std::sort(keys->begin(), keys->end());

	auto tmerge = chrono::high_resolution_clock::now();
	

    // Set the precision to 1 for a single decimal place
	cout << std::fixed;
    cout << std::setprecision(1);

	BRCMapNode* node;
	cout << "{";
	for (string city : *keys) {
		node = maps[0].get(city.c_str());
		cout << city << "=" << node->min/10.0f << "," << (node->total/10.0f)/node->count << "," << node->max/10.0f << ", ";
	}

	auto endtime = chrono::high_resolution_clock::now();
	auto totaltime = endtime - start;
	auto parsetime = tparse - start;
	auto mergeandsorttime = tmerge - tparse;
	auto printtime = endtime - tmerge;

    cout << std::setprecision(6);

	long long microseconds = chrono::duration_cast<chrono::microseconds>(totaltime).count();
	cout << "\n\n\nTotal run time: " << microseconds << "us" << "   --->   " << (microseconds / 1000000.0f) << "s" << std::endl;
	
	microseconds = chrono::duration_cast<chrono::microseconds>(parsetime).count();
	cout << "     Parse time: " << microseconds << "us" << "   --->   " << (microseconds / 1000000.0f) << "s" << std::endl;
	
	microseconds = chrono::duration_cast<chrono::microseconds>(mergeandsorttime).count();
	cout << "     Merge and sort time: " << microseconds << "us" << "   --->   " << (microseconds / 1000000.0f) << "s" << std::endl;

	microseconds = chrono::duration_cast<chrono::microseconds>(printtime).count();
	cout << "     Print out time: " << microseconds << "us" << "   --->   " << (microseconds / 1000000.0f) << "s" << std::endl;
	
	cout << "File size: " << size << std::endl;

	close(fd);

	return 0;
}
