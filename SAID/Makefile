NAME = parser_test

CXX = c++
CXXFLAGS = -Wall -Wextra -Werror -std=c++98 -I../meryem

SRCS = main.cpp HttpRequest.cpp HttpResponse.cpp \
       ../meryem/ConfigFileParsing.cpp ../meryem/Server.cpp ../meryem/Location.cpp

OBJS = $(SRCS:.cpp=.o)
HEADERS = HttpRequest.hpp HttpResponse.hpp ../meryem/ConfigFileParsing.hpp ../meryem/Server.hpp ../meryem/Location.hpp

all: $(NAME)

$(NAME): $(OBJS) 
	$(CXX) $(CXXFLAGS) $(OBJS) -o $(NAME)

%.o: %.cpp $(HEADERS)
	$(CXX) $(CXXFLAGS) -c $< -o $@

clean:
	rm -f $(OBJS)

fclean: clean
	rm -f $(NAME)

re: fclean all

.PHONY: all clean fclean re
