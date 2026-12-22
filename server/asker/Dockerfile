FROM python:3.14.11-alpine
# 2.2.0 logs an error after every message it delivers.
RUN pip install --no-cache-dir --root-user-action=ignore paho-mqtt==2.1.0
COPY asker.py /
USER nobody
CMD ["python", "-u", "/asker.py"]
